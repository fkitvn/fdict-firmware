#include "fd_tts_sano.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "fd_espeak_data.h"
#include "fd_g2p.h"
#include "fd_resample.h"
#include "snt_tiny.h"
#include "snt_tiny_model.h"

static const char *TAG = "fd_sano";

#define ESPEAK_BASE  "/espeak"
#define STACK_B      (64 * 1024)    /* espeak: MakePhonemeList ~40 KB mang cuc bo */
#define TASK_PRIO    3              /* duoi fd_audio (5) va LVGL (4) */
#define SENT_MAX     400            /* id / cau (quyet dinh arena: 24.4 KB + 164 B/id) */
#define IDS_CAP      2048           /* tong id cho ca van ban */
#define CHUNK        256            /* mau PCM 24 kHz moi callback */
#define OUT_MAX      (16000 * 60)   /* toi da 60 s am / viec */
#define OUT_INIT     (16000 * 4)
#define GAP_SAMPLES  (16000 * 60 / 1000)   /* 60 ms im giua cac cau */
#define PCM_GAIN     30000.0f
#define YIELD_US     40000          /* nhuong CPU 1 tick moi ~40 ms (khong de IDLE doi -> task WDT) */
#define PSRAM        (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)

enum { ST_OFF, ST_INIT, ST_READY, ST_FAIL };
static _Atomic int s_state = ST_OFF;
static SemaphoreHandle_t s_req, s_done;
static atomic_bool s_cancel, s_job_done;
static bool s_job_active;   /* chi phia goi (fd_audio) doc/ghi */

/* Du lieu viec: phia goi ghi truoc khi give s_req; task ghi ket qua truoc khi dat s_job_done. */
static char s_text[FD_TTS_SANO_TEXT_MAX + 1];
static int s_speed = 100;
static int16_t *s_out;
static size_t s_n, s_cap;
static esp_err_t s_err;
static bool s_full;
static int64_t s_last_yield;

static snt_tiny_model s_model;
static void *s_arena;
static size_t s_arena_b;
static int32_t *s_ids;
static fd_rs_t *s_rs;

static bool ensure(size_t extra)
{
    if (s_n + extra <= s_cap) return true;
    if (s_n + extra > OUT_MAX) return false;
    size_t nc = s_cap ? s_cap * 2 : OUT_INIT;
    while (nc < s_n + extra) nc *= 2;
    if (nc > OUT_MAX) nc = OUT_MAX;
    int16_t *nb = heap_caps_realloc(s_out, nc * sizeof(int16_t), PSRAM);
    if (!nb) return false;
    s_out = nb;
    s_cap = nc;
    return true;
}

static int pcm_cb(const float *pcm, int n, void *user)
{
    (void)user;
    if (atomic_load(&s_cancel)) return 1;
    if (!ensure((size_t)n * 2 / 3 + 4)) {
        s_full = true;
        return 1;
    }
    s_n += fd_rs_push(s_rs, pcm, (size_t)n, s_out + s_n, s_cap - s_n);
    int64_t now = esp_timer_get_time();
    if (now - s_last_yield > YIELD_US) {
        vTaskDelay(1);
        s_last_yield = esp_timer_get_time();
    }
    return 0;
}

static void synth_job(void)
{
    int64_t t0 = esp_timer_get_time();
    s_last_yield = t0;
    s_out = NULL;
    s_n = s_cap = 0;
    s_full = false;
    s_err = ESP_OK;
    int ns = 0;
    int total = fd_g2p_text(s_text, s_ids, IDS_CAP, SENT_MAX, &ns);
    int64_t t_g2p = esp_timer_get_time();
    if (total <= 0) {
        ESP_LOGW(TAG, "g2p: khong co phoneme (%d)", total);
        s_err = total < 0 ? ESP_FAIL : ESP_ERR_INVALID_ARG;
        return;
    }
    snt_tiny_params p;
    snt_tiny_default_params(&p);
    p.length_scale = 100.0f / (float)s_speed;
    p.chunk_samples = CHUNK;
    int start = 0, si = 0;
    while (start < total && !s_full) {
        int end = start;
        while (end < total && s_ids[end] != 2) end++;
        if (end >= total) break;
        int len = end - start + 1;
        if (si > 0) {
            if (!ensure(GAP_SAMPLES)) { s_full = true; break; }
            memset(s_out + s_n, 0, GAP_SAMPLES * sizeof(int16_t));
            s_n += GAP_SAMPLES;
        }
        fd_rs_init(s_rs, PCM_GAIN);
        snt_tiny_stats st;
        int rc = snt_tiny_synthesize(&s_model, &p, s_arena, s_arena_b, s_ids + start, len, pcm_cb, NULL, &st);
        if (atomic_load(&s_cancel)) { s_err = ESP_ERR_INVALID_STATE; return; }
        if (rc == SNT_TINY_E_ABORTED && s_full) {
            ESP_LOGW(TAG, "cat vi qua %d s", (int)(OUT_MAX / 16000));
            break;
        }
        if (rc != SNT_TINY_OK) {
            ESP_LOGE(TAG, "synth cau %d (%d id) loi %d: %s", si, len, rc, snt_tiny_strerror(rc));
            s_err = ESP_FAIL;
            return;
        }
        if (ensure(FD_RS_HALF + 2)) s_n += fd_rs_flush(s_rs, s_out + s_n, s_cap - s_n);
        start = end + 1;
        si++;
    }
    int64_t t1 = esp_timer_get_time();
    unsigned audio_ms = (unsigned)(s_n * 1000 / 16000);
    unsigned synth_ms = (unsigned)((t1 - t_g2p) / 1000);
    ESP_LOGI(TAG, "\"%.40s\": %d cau, %d id, am %u ms, g2p %d ms, tong hop %u ms (RTF %.2f), stack con %u B",
             s_text, ns, total, audio_ms, (int)((t_g2p - t0) / 1000), synth_ms,
             audio_ms ? (double)synth_ms / audio_ms : 0.0, (unsigned)uxTaskGetStackHighWaterMark(NULL));
    if (!s_n) s_err = ESP_FAIL;
}

static bool init_engine(void)
{
    int64_t t0 = esp_timer_get_time();
    esp_err_t e = fd_espeak_vfs_mount(ESPEAK_BASE);
    if (e != ESP_OK) { ESP_LOGE(TAG, "VFS %s loi %s", ESPEAK_BASE, esp_err_to_name(e)); return false; }
    int rc = fd_g2p_init(ESPEAK_BASE);
    if (rc) { ESP_LOGE(TAG, "espeak-ng init loi %d", rc); return false; }
    int64_t t1 = esp_timer_get_time();
    size_t blob_b = 0;
    const uint8_t *blob = snt_tiny_model_en_hfc_26k(&blob_b);
    rc = snt_tiny_load(&s_model, blob, blob_b);
    if (rc) { ESP_LOGE(TAG, "model loi %d: %s", rc, snt_tiny_strerror(rc)); return false; }
    rc = snt_tiny_arena_bytes(&s_model, SENT_MAX, CHUNK, &s_arena_b);
    if (rc) { ESP_LOGE(TAG, "arena loi %d", rc); return false; }
    s_arena = heap_caps_aligned_alloc(16, s_arena_b, PSRAM);
    s_ids = heap_caps_malloc(IDS_CAP * sizeof(int32_t), PSRAM);
    s_rs = heap_caps_malloc(sizeof(fd_rs_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_rs) s_rs = heap_caps_malloc(sizeof(fd_rs_t), PSRAM);
    if (!s_arena || !s_ids || !s_rs) { ESP_LOGE(TAG, "het bo nho (arena %u B)", (unsigned)s_arena_b); return false; }
    ESP_LOGI(TAG, "san sang: espeak-ng %d ms, model %u B, arena %u B PSRAM; PSRAM free %u KB, noi bo free %u KB",
             (int)((t1 - t0) / 1000), (unsigned)blob_b, (unsigned)s_arena_b,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
    return true;
}

static void worker(void *arg)
{
    (void)arg;
    atomic_store(&s_state, init_engine() ? ST_READY : ST_FAIL);
    if (atomic_load(&s_state) != ST_READY) {
        ESP_LOGW(TAG, "tat sanoTTS, dung Pico");
        vTaskSuspend(NULL);   /* stack PSRAM: khong tu xoa (vTaskDeleteWithCaps can task khac) */
    }
    for (;;) {
        xSemaphoreTake(s_req, portMAX_DELAY);
        synth_job();
        atomic_store(&s_job_done, true);
        xSemaphoreGive(s_done);
    }
}

void fd_tts_sano_start(void)
{
    int expect = ST_OFF;
    if (!atomic_compare_exchange_strong(&s_state, &expect, ST_INIT)) return;
    s_req = xSemaphoreCreateBinary();
    s_done = xSemaphoreCreateBinary();
    TaskHandle_t h = NULL;
    if (!s_req || !s_done ||
        xTaskCreatePinnedToCoreWithCaps(worker, "fd_sano", STACK_B, NULL, TASK_PRIO, &h, tskNO_AFFINITY, PSRAM) != pdPASS) {
        ESP_LOGE(TAG, "khong tao duoc task (stack %u KB PSRAM)", (unsigned)(STACK_B / 1024));
        atomic_store(&s_state, ST_FAIL);
    }
}

bool fd_tts_sano_ready(void)
{
    return atomic_load(&s_state) == ST_READY;
}

esp_err_t fd_tts_sano_submit(const char *text, int speed_pct)
{
    if (!text || !*text) return ESP_ERR_INVALID_ARG;
    if (!fd_tts_sano_ready() || s_job_active) return ESP_ERR_INVALID_STATE;
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p && k < FD_TTS_SANO_TEXT_MAX; p++) {
        unsigned char c = *p;
        s_text[k++] = (char)(c < 0x20 || c == 0x7f ? ' ' : c);
    }
    while (k && ((unsigned char)s_text[k - 1] & 0xC0) == 0x80) k--;   /* khong cat giua ky tu UTF-8 */
    if (k && ((unsigned char)s_text[k - 1] & 0xC0) == 0xC0) k--;
    s_text[k] = 0;
    if (!k) return ESP_ERR_INVALID_ARG;
    s_speed = speed_pct < 50 ? 50 : speed_pct > 200 ? 200 : speed_pct;
    atomic_store(&s_cancel, false);
    atomic_store(&s_job_done, false);
    xSemaphoreTake(s_done, 0);   /* bo tin hieu cu */
    s_job_active = true;
    xSemaphoreGive(s_req);
    return ESP_OK;
}

bool fd_tts_sano_poll(uint32_t wait_ms)
{
    if (!s_job_active || atomic_load(&s_job_done)) return true;
    if (wait_ms) xSemaphoreTake(s_done, pdMS_TO_TICKS(wait_ms));
    return atomic_load(&s_job_done);
}

esp_err_t fd_tts_sano_take(int16_t **out, size_t *count)
{
    if (!out || !count) return ESP_ERR_INVALID_ARG;
    *out = NULL;
    *count = 0;
    if (!s_job_active || !atomic_load(&s_job_done)) return ESP_ERR_INVALID_STATE;
    s_job_active = false;
    if (s_err != ESP_OK || !s_out || !s_n) {
        heap_caps_free(s_out);
        s_out = NULL;
        return s_err != ESP_OK ? s_err : ESP_FAIL;
    }
    *out = s_out;
    *count = s_n;
    s_out = NULL;
    s_n = s_cap = 0;
    return ESP_OK;
}

const char *fd_tts_sano_last_text(void)
{
    return s_text;
}

void fd_tts_sano_cancel(void)
{
    if (!s_job_active) return;
    atomic_store(&s_cancel, true);
    while (!atomic_load(&s_job_done)) xSemaphoreTake(s_done, pdMS_TO_TICKS(50));
    atomic_store(&s_cancel, false);
    heap_caps_free(s_out);
    s_out = NULL;
    s_n = s_cap = 0;
    s_job_active = false;
}
