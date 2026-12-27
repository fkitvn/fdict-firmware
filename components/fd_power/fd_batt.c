/* Doc dien ap pin qua ADC1 oneshot + hieu chuan curve-fitting.
 * Phan cung FNK0104A/B: Vbat -> cau chia 1:2 -> GPIO9 (ADC1_CH8), theo Freenove Sketch_05.1_Battery_Voltage.
 * Timer esp_timer 30 s (khong chay trong task LVGL); UI doc fd_batt_get_pct() trong on_tick (da giu lock LVGL).
 * TP4054: chan CHRG khong noi ve MCU -> khong phat hien dang sac.
 * 5.8.0: 17 mau cach 200 us, trung binh 9 mau giua (bo mau sut ap do Wi-Fi/loa); EMA 1/8;
 * % hien thi doi toi da +-1% moi 30 s, chi tang khi muc tieu cao hon it nhat 2%. */
#include "fd_batt.h"
#include "sdkconfig.h"

#if CONFIG_FD_BATTERY_ENABLE
#include <stdatomic.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

#define TAG "fd_batt"
#define BATT_SAMPLES 17
#define BATT_KEEP 9
#define BATT_SAMPLE_GAP_US 200
#define BATT_PERIOD_US (30LL * 1000 * 1000)
#define BATT_LOG_EVERY 6   /* 6 x 30 s = 3 phut */

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_ch;
static esp_timer_handle_t s_timer;
static atomic_int s_mv = -1, s_pct = -1;
static int s_mv_ema = -1;
static int s_log_ticks;

/* Duong cong xa Li-ion 1 cell duoi tai ESP32-S3 + LCD (mV -> %), thap hon dien ap nghi khoang 80-120 mV */
static const struct { int mv, pct; } CURVE[] = {
    {4180, 100}, {4080, 90}, {3980, 80}, {3890, 70}, {3810, 60}, {3740, 50},
    {3680, 40}, {3630, 30}, {3570, 20}, {3480, 10}, {3380, 5}, {3250, 0},
};

static int mv_to_pct(int mv)
{
    if (mv >= CURVE[0].mv) return 100;
    for (size_t i = 1; i < sizeof(CURVE) / sizeof(CURVE[0]); i++) {
        if (mv >= CURVE[i].mv) {
            int dm = CURVE[i - 1].mv - CURVE[i].mv, dp = CURVE[i - 1].pct - CURVE[i].pct;
            return CURVE[i].pct + (mv - CURVE[i].mv) * dp / dm;
        }
    }
    return 0;
}

/* Lay BATT_SAMPLES mau cach nhau BATT_SAMPLE_GAP_US, sap xep, tra ve trung binh BATT_KEEP mau giua (mV tai ADC).
 * Tra ve -1 neu khong doc duoc mau nao. */
static int batt_sample_mv(void)
{
    int s[BATT_SAMPLES], n = 0;
    for (int i = 0; i < BATT_SAMPLES; i++) {
        if (i > 0) esp_rom_delay_us(BATT_SAMPLE_GAP_US);
        int mv;
        if (adc_oneshot_get_calibrated_result(s_adc, s_cali, s_ch, &mv) == ESP_OK) s[n++] = mv;
    }
    if (n == 0) return -1;
    for (int i = 1; i < n; i++) {
        int v = s[i], j = i - 1;
        while (j >= 0 && s[j] > v) {
            s[j + 1] = s[j];
            j--;
        }
        s[j + 1] = v;
    }
    int keep = n < BATT_KEEP ? n : BATT_KEEP;
    int start = (n - keep) / 2, sum = 0;
    for (int i = 0; i < keep; i++) sum += s[start + i];
    return sum / keep;
}

static void batt_read(void *arg)
{
    (void)arg;
    int raw = batt_sample_mv();
    if (raw < 0) {
        ESP_LOGW(TAG, "batt: doc ADC loi");
        return;
    }
    int mv = raw * CONFIG_FD_BATTERY_DIVIDER / 100;
    int old = atomic_load(&s_pct);
    int pct;
    if (old < 0 || s_mv_ema < 0) {
        s_mv_ema = mv;                 /* lan doc dau khi khoi dong: nhan ngay */
        pct = mv_to_pct(s_mv_ema);
    } else {
        s_mv_ema = (s_mv_ema * 7 + mv) / 8;   /* EMA alpha 1/8 */
        int target = mv_to_pct(s_mv_ema);
        pct = old;
        if (s_mv_ema <= 3250) {
            pct = 0;                   /* pin can: bao 0% ngay */
        } else if (s_mv_ema <= 3300 && target < old) {
            pct = old - 5;             /* gan can: giam nhanh hon, khong thap hon muc tieu */
            if (pct < target) pct = target;
            if (pct < 0) pct = 0;
        } else if (target >= old + 2) {
            pct = old + 1;             /* tre tang: chi tang khi muc tieu cao hon it nhat 2% */
        } else if (target < old) {
            pct = old - 1;
        }
        if (pct > 100) pct = 100;
    }
    atomic_store(&s_pct, pct);
    atomic_store(&s_mv, s_mv_ema);

    if (old < 0 || pct != old || ++s_log_ticks >= BATT_LOG_EVERY) {
        ESP_LOGI(TAG, "batt: %d mV %d%% (muc tieu %d%%)", s_mv_ema, pct, mv_to_pct(s_mv_ema));
        s_log_ticks = 0;
    } else {
        ESP_LOGD(TAG, "batt: %d mV %d%%", s_mv_ema, pct);
    }
}

esp_err_t fd_batt_init(void)
{
    adc_unit_t unit;
    esp_err_t err = adc_oneshot_io_to_channel(CONFIG_FD_BATTERY_ADC_GPIO, &unit, &s_ch);
    if (err != ESP_OK || unit != ADC_UNIT_1) {
        ESP_LOGE(TAG, "GPIO%d khong phai ADC1", CONFIG_FD_BATTERY_ADC_GPIO);
        return ESP_ERR_INVALID_ARG;
    }
    const adc_oneshot_unit_init_cfg_t ucfg = {.unit_id = ADC_UNIT_1, .clk_src = 0, .ulp_mode = ADC_ULP_MODE_DISABLE};
    if ((err = adc_oneshot_new_unit(&ucfg, &s_adc)) != ESP_OK) return err;
    const adc_oneshot_chan_cfg_t ccfg = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    if ((err = adc_oneshot_config_channel(s_adc, s_ch, &ccfg)) != ESP_OK) return err;
    const adc_cali_curve_fitting_config_t kcfg = {
        .unit_id = ADC_UNIT_1, .chan = s_ch, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    if ((err = adc_cali_create_scheme_curve_fitting(&kcfg, &s_cali)) != ESP_OK) {
        ESP_LOGE(TAG, "cali: %s", esp_err_to_name(err));
        return err;
    }
    batt_read(NULL);
    const esp_timer_create_args_t targs = {.callback = batt_read, .arg = NULL, .dispatch_method = ESP_TIMER_TASK,
                                           .name = "batt", .skip_unhandled_events = true};
    if ((err = esp_timer_create(&targs, &s_timer)) != ESP_OK) return err;
    ESP_LOGI(TAG, "GPIO%d (ADC1_CH%d), chia x%d/100, chu ky 30 s", CONFIG_FD_BATTERY_ADC_GPIO, (int)s_ch,
             CONFIG_FD_BATTERY_DIVIDER);
    return esp_timer_start_periodic(s_timer, BATT_PERIOD_US);
}

int fd_batt_get_pct(void) { return atomic_load(&s_pct); }
int fd_batt_get_mv(void) { return atomic_load(&s_mv); }

#else
esp_err_t fd_batt_init(void) { return ESP_OK; }
int fd_batt_get_pct(void) { return -1; }
int fd_batt_get_mv(void) { return -1; }
#endif
