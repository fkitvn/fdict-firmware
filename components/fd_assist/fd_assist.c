/* 5.7.0 Tro ly AI (xiaozhi-esp32-server, giao thuc WebSocket v1). Xem fd_assist.h.
 *
 * Task:
 *  - fd_ai_ctl (stack noi 8 KB, song theo phien): lay cau hinh (HTTP POST qua fd_ota), mo luong am thanh, WebSocket,
 *    hello, roi xu ly lenh (nghe / dung / cat / hoi chu / dong). Dong phien: dung codec -> dong WS -> dong luong am thanh.
 *  - fd_ai_codec (stack PSRAM 32 KB vi libopus dung alloca): mic 16 kHz -> Opus 60 ms -> WS nhi phan;
 *    goi Opus tu may chu -> giai ma o 16 kHz (Opus giai ma duoc ca luong 24 kHz) -> fd_audio_duplex_write.
 *    Khong cham flash / NVS / LVGL.
 *  fd_ai_ctl doc NVS fd/ai_name|ai_lang|ai_mode|ai_role (do man thiet lap, scr_assistant_setup.c, ghi) truoc khi mo WebSocket va gui
 *  trong hello: "assistant":{"name","lang","mode","role"} (xiaozhi-esp32-server ap dung theo tung ket noi).
 *  - task cua esp_websocket_client: su kien -> phan tich JSON (stt/llm/tts/hello) -> vong su kien + trang thai;
 *    goi Opus -> MessageBuffer PSRAM (day thi bo goi).
 * Am thanh: Opus ca hai chieu (may chu luon nhan Opus; PCM chi duoc ton trong o mot so duong). */
#include "fd_assist.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "esp_wifi.h"
#include "fd_audio.h"
#include "fd_net.h"
#include "fd_ota.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/message_buffer.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/idf_additions.h"
#include "nvs.h"
#include "opus.h"

static const char *TAG = "fd_ai";

#define SR              16000
#define FRAME           960                 /* 60 ms @ 16 kHz */
#define DEC_MAX         (SR * 120 / 1000)   /* goi Opus dai nhat 120 ms */
#define PKT_MAX         1500
#define DL_BYTES        (24 * 1024)         /* ~ vai giay Opus tai xuong */
#define EV_MAX          16
#define CONNECT_MS      15000               /* TLS qua Cloudflare tren Wi-Fi yeu: bat tay co the mat 4-8 s */
#define HELLO_MS        10000
#define THINK_MS        25000
#define LISTEN_MAX_MS   30000               /* nghe thu cong toi da 30 s roi tu gui */
#define CFG_RESP        1536
#define TX_BYTES        (12 * 1024)         /* hang doi mic -> WS (~5 s Opus). Day thi BO KHUNG, khong dong phien */
#define SEND_MS         6000                /* gui WS: cho toi da (thu cu 300 ms lam thu vien NGAT ket noi khi lien ket nghen ~0,3 s) */
#define RECON_WINDOW_MS 25000               /* ket noi lai ngam: tong thoi gian toi da */
#define RECON_TRIES     4
#define RECON_BURST     8                   /* qua 8 lan trong 120 s: bo cuoc (hien loi nhu cu) */
#define LINK_LOG_MS     5000

#define BIT_CONN   BIT0
#define BIT_HELLO  BIT1
#define BIT_CLOSED BIT2
#define BIT_CODEC_DONE BIT3
#define BIT_TX_DONE BIT4

typedef enum { CMD_LISTEN_ON = 1, CMD_LISTEN_OFF, CMD_ABORT, CMD_TEXT, CMD_STOP } cmd_kind_t;
typedef struct { uint8_t kind; char *text; } cmd_t;

typedef struct {
    char ws_url[208];
    char token[160];
    char device[20];
    char client[40];
    char name[32];   /* NVS fd/ai_name */
    char lang[8];    /* NVS fd/ai_lang: vi | en | fr */
    char mode[8];    /* NVS fd/ai_mode: auto | manual */
    char role[8];    /* NVS fd/ai_role: tutor | friend | quiz */
} cfg_t;

typedef struct { int kind; char text[FD_AI_TEXT_MAX]; } ev_t;

static EXT_RAM_BSS_ATTR cfg_t s_cfg;
static EXT_RAM_BSS_ATTR ev_t s_ev[EV_MAX];
static EXT_RAM_BSS_ATTR char s_rxbuf[4096];   /* ghep khung WS bi chia (payload_offset) */
static int s_ev_head, s_ev_n;
static SemaphoreHandle_t s_ev_mx;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static volatile int s_state = FD_AI_OFF;
static volatile bool s_active;          /* co task ctl dang song */
static volatile bool s_mic;             /* codec: dang gui mic */
static volatile bool s_accept;          /* nhan goi am thanh tai xuong */
static volatile bool s_dl_flush;        /* codec: bo goi cu + xa vong phat */
static volatile bool s_codec_stop;
static volatile bool s_tts_done;        /* may chu bao tts stop */
static volatile bool s_auto;
static volatile bool s_quit;           /* man hinh da dong: ctl bo cac buoc con lai */
static volatile int64_t s_think_at, s_listen_at;
static char s_err[16];
static char s_mode_ovr[8];   /* "auto" | "manual" | rong; ghi tu task LVGL truoc connect */
static QueueHandle_t s_q;
static EventGroupHandle_t s_eg;
static MessageBufferHandle_t s_dl;
static esp_websocket_client_handle_t s_ws;   /* chi doi / huy trong task ctl, dung (gui) duoi s_ws_mx */
static SemaphoreHandle_t s_ws_mx;
static MessageBufferHandle_t s_tx;           /* Opus mic: codec -> task fd_ai_tx -> WS */
static volatile bool s_tx_flush;
static volatile bool s_quiet;                /* ket noi lai ngam: fail() chi ghi log */
static volatile uint32_t s_tx_ok, s_tx_slow, s_tx_err, s_tx_drop, s_q_drop, s_reconn_n;
static volatile int64_t s_tx_ok_at;
static int64_t s_recon_ts[RECON_BURST];
static int s_recon_i;
static int s_rx_op, s_rx_len;

/* ---------- tien ich ---------- */

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void set_state(int st) { s_state = st; }

/* Debug: mic bat/tat o mot cho (log khi doi trang thai, kem che do + trang thai phien + muc dem vong mic). */
static void mic_ctl(bool on)
{
    static int s_mic_hw = -1;
    if (s_mic_hw != (int)on) {
        size_t mb = 0;
        fd_audio_duplex_fill(&mb, NULL);
        ESP_LOGI(TAG, "mic %s t=%lld: %d Hz mono 60 ms opus, mode=%s state=%d ring=%uB", on ? "ON" : "OFF", (long long)now_ms(), SR,
                 s_auto ? "auto" : "manual", (int)s_state, (unsigned)mb);
        s_mic_hw = on;
    }
    fd_audio_duplex_mic(on);
}

static void set_err(const char *code)
{
    taskENTER_CRITICAL(&s_mux);
    strlcpy(s_err, code ? code : "", sizeof(s_err));
    taskEXIT_CRITICAL(&s_mux);
}

/* Giu ky tu font Noto cua may ve duoc (Latin, tieng Viet, IPA, dau cau); bo emoji, chu Han... */
static bool cp_ok(uint32_t c)
{
    return (c >= 0x20 && c <= 0x7E) || (c >= 0xA0 && c <= 0x17F) || c == 0x1A0 || c == 0x1A1 || c == 0x1AF ||
           c == 0x1B0 || (c >= 0x250 && c <= 0x36F) || (c >= 0x1EA0 && c <= 0x1EF9) || (c >= 0x2013 && c <= 0x2014) ||
           (c >= 0x2018 && c <= 0x201D) || c == 0x2022 || c == 0x2026;
}

static void clean_text(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    bool sp = false;
    const unsigned char *p = (const unsigned char *)(in ? in : "");
    while (*p && o + 5 < cap) {
        uint32_t c;
        int n;
        if (*p < 0x80) { c = *p; n = 1; }
        else if ((*p & 0xE0) == 0xC0) { c = *p & 0x1F; n = 2; }
        else if ((*p & 0xF0) == 0xE0) { c = *p & 0x0F; n = 3; }
        else if ((*p & 0xF8) == 0xF0) { c = *p & 0x07; n = 4; }
        else { p++; continue; }
        bool bad = false;
        for (int i = 1; i < n; i++) {
            if ((p[i] & 0xC0) != 0x80) { bad = true; n = i; break; }
            c = (c << 6) | (p[i] & 0x3F);
        }
        if (!bad && (c == '\n' || c == '\r' || c == '\t')) c = ' ';
        if (bad || !cp_ok(c)) { p += n; continue; }
        if (c == ' ') {
            if (sp || o == 0) { p += n; continue; }
            sp = true;
        } else sp = false;
        if (c == ' ') out[o++] = ' ';
        else { memcpy(out + o, p, n); o += n; }
        p += n;
    }
    while (o && out[o - 1] == ' ') o--;
    out[o] = 0;
}

static void ev_push(int kind, const char *text)
{
    if (!s_ev_mx) return;
    char tmp[FD_AI_TEXT_MAX];
    clean_text(text, tmp, sizeof(tmp));
    if (kind != FD_AI_EV_ERR && !tmp[0]) return;
    xSemaphoreTake(s_ev_mx, portMAX_DELAY);
    if (s_ev_n == EV_MAX) { s_ev_head = (s_ev_head + 1) % EV_MAX; s_ev_n--; }   /* day: bo cu nhat */
    ev_t *e = &s_ev[(s_ev_head + s_ev_n) % EV_MAX];
    e->kind = kind;
    strlcpy(e->text, tmp, sizeof(e->text));
    s_ev_n++;
    xSemaphoreGive(s_ev_mx);
}

/* Ghi ma loi; trang thai ERROR chi dat khi ctl da dong xong (connect lai ngay sau do luon duoc). */
static void fail(const char *code)
{
    if (s_quiet) { ESP_LOGW(TAG, "reconnect: buoc that bai (%s)", code ? code : "?"); return; }
    set_err(code);
    ev_push(FD_AI_EV_ERR, code);
    s_mic = false;
}

/* Chi goi khi giu s_ws_mx. */
static bool ws_up(void) { return s_ws && esp_websocket_client_is_connected(s_ws); }

static bool send_json(const char *s)
{
    bool ok = false;
    if (xSemaphoreTake(s_ws_mx, pdMS_TO_TICKS(SEND_MS + 1000)) != pdTRUE) return false;
    if (ws_up()) ok = esp_websocket_client_send_text(s_ws, s, (int)strlen(s), pdMS_TO_TICKS(SEND_MS)) >= 0;
    xSemaphoreGive(s_ws_mx);
    return ok;
}

/* Cho task gui bom het khung mic (toi da ms) de lenh "listen stop" khong vuot truoc khung cuoi. */
static void tx_drain(int ms)
{
    int64_t t = now_ms();
    while (s_tx && xMessageBufferIsEmpty(s_tx) == pdFALSE && now_ms() - t < ms) vTaskDelay(pdMS_TO_TICKS(10));
    vTaskDelay(pdMS_TO_TICKS(20));
}

static void send_listen(const char *st)
{
    char b[96];
    snprintf(b, sizeof(b), "{\"type\":\"listen\",\"state\":\"%s\",\"mode\":\"%s\"}", st, s_auto ? "auto" : "manual");
    send_json(b);
}

static void dl_flush(void)
{
    s_accept = false;
    s_dl_flush = true;
    fd_audio_duplex_flush();
}

/* ---------- WebSocket ---------- */

static void on_text(const char *buf, int len)
{
    cJSON *j = cJSON_ParseWithLength(buf, (size_t)len);
    if (!j) return;
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItem(j, "type"));
    const char *state = cJSON_GetStringValue(cJSON_GetObjectItem(j, "state"));
    const char *text = cJSON_GetStringValue(cJSON_GetObjectItem(j, "text"));
    if (!type) type = "";
    if (!strcmp(type, "hello")) {
        ESP_LOGI(TAG, "rx hello t=%lld", (long long)now_ms());
        xEventGroupSetBits(s_eg, BIT_HELLO);
    } else if (!strcmp(type, "stt")) {
        ESP_LOGI(TAG, "stt: %s", (text && text[0]) ? text : "(empty)");
        if (text && text[0]) ev_push(FD_AI_EV_STT, text);
        if (s_state == FD_AI_LISTENING && s_auto) { s_mic = false; mic_ctl(false); }   /* auto: VAD may chu da cat cau */
        if (s_state == FD_AI_LISTENING || s_state == FD_AI_IDLE) { s_think_at = now_ms(); set_state(FD_AI_THINKING); }
    } else if (!strcmp(type, "llm")) {
        const char *emo = cJSON_GetStringValue(cJSON_GetObjectItem(j, "emotion"));
        if (emo && emo[0]) ev_push(FD_AI_EV_EMO, emo);
    } else if (!strcmp(type, "tts")) {
        if (state && strcmp(state, "sentence_start")) ESP_LOGI(TAG, "rx tts %s t=%lld", state, (long long)now_ms());
        if (state && !strcmp(state, "start")) {
            if (s_state != FD_AI_LISTENING) {   /* dang nghe (nguoi dung cat loi): bo cau tra loi cu */
                s_mic = false;
                mic_ctl(false);
                s_tts_done = false;
                s_accept = true;
                set_state(FD_AI_SPEAKING);
            }
        } else if (state && !strcmp(state, "sentence_start")) {
            if (text && s_accept) ev_push(FD_AI_EV_TTS, text);
        } else if (state && !strcmp(state, "stop")) {
            s_tts_done = true;
        }
    } else if (!strcmp(type, "alert") || !strcmp(type, "system")) {
        if (text && text[0]) ev_push(FD_AI_EV_INFO, text);
    }
    cJSON_Delete(j);
}

static void ws_evt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base;
    esp_websocket_event_data_t *d = data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED: ESP_LOGI(TAG, "ws connected t=%lld", (long long)now_ms()); xEventGroupSetBits(s_eg, BIT_CONN); break;
    case WEBSOCKET_EVENT_ERROR:
        if (d) ESP_LOGW(TAG, "ws error t=%lld type=%d tls=0x%x stack=%d errno=%d hs=%d rssi=%d", (long long)now_ms(), (int)d->error_handle.error_type,
                        (unsigned)d->error_handle.esp_tls_last_esp_err, d->error_handle.esp_tls_stack_err, d->error_handle.esp_transport_sock_errno,
                        d->error_handle.esp_ws_handshake_status_code, fd_net_rssi());
        else ESP_LOGW(TAG, "ws error t=%lld", (long long)now_ms());
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
    case WEBSOCKET_EVENT_FINISH:
        ESP_LOGW(TAG, "ws closed (ev %d) t=%lld rssi=%d wifi=%d", (int)id, (long long)now_ms(), fd_net_rssi(), (int)fd_net_is_connected());
        xEventGroupClearBits(s_eg, BIT_CONN);
        xEventGroupSetBits(s_eg, BIT_CLOSED);
        break;
    case WEBSOCKET_EVENT_DATA: {
        if (!d || d->data_len < 0) break;
        int op = d->op_code;
        if (op == 0x08 || op == 0x09 || op == 0x0A) break;   /* close / ping / pong */
        if (d->payload_offset == 0) { s_rx_op = op ? op : s_rx_op; s_rx_len = 0; }
        if (d->payload_len > (int)sizeof(s_rxbuf) || s_rx_len + d->data_len > (int)sizeof(s_rxbuf)) { s_rx_len = -1; break; }
        if (s_rx_len < 0) break;
        memcpy(s_rxbuf + s_rx_len, d->data_ptr, d->data_len);
        s_rx_len += d->data_len;
        if (d->payload_offset + d->data_len < d->payload_len) break;   /* con phan sau */
        if (s_rx_op == 0x01) on_text(s_rxbuf, s_rx_len);
        else if (s_rx_op == 0x02 && s_accept && s_rx_len > 0 && s_rx_len <= PKT_MAX && s_dl)
            xMessageBufferSend(s_dl, s_rxbuf, s_rx_len, 0);   /* day: bo goi */
        s_rx_len = 0;
        break;
    }
    default: break;
    }
}

/* ---------- codec ---------- */

static void codec_task(void *arg)
{
    (void)arg;
    int err = 0;
    OpusEncoder *enc = opus_encoder_create(SR, 1, OPUS_APPLICATION_VOIP, &err);
    OpusDecoder *dec = opus_decoder_create(SR, 1, &err);
    int16_t *pcm = heap_caps_malloc(DEC_MAX * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *pkt = heap_caps_malloc(PKT_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!enc || !dec || !pcm || !pkt) {
        ESP_LOGE(TAG, "codec: thieu bo nho (opus err %d enc=%d dec=%d pcm=%d pkt=%d)", err, enc != NULL, dec != NULL, pcm != NULL, pkt != NULL);
        s_codec_stop = true;
    } else {
        opus_encoder_ctl(enc, OPUS_SET_COMPLEXITY(0));
        opus_encoder_ctl(enc, OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    }
    int have = 0;
    /* Debug: thong ke 1 lan nghe (seq = so khung 60 ms da ma hoa; log khung 1..5 + moi 20 khung; loi/im lang log ngay, lap lai thi thua). */
    bool mic_run = false;
    uint32_t seq = 0, enc_e = 0, snd_e = 0, rd_to = 0, quiet = 0, bytes = 0;
    int64_t t0 = 0;
    while (!s_codec_stop) {
        if (s_dl_flush) {
            s_dl_flush = false;
            xMessageBufferReset(s_dl);
            opus_decoder_ctl(dec, OPUS_RESET_STATE);
        }
        if (s_mic) {
            if (!mic_run) {
                mic_run = true;
                seq = enc_e = snd_e = rd_to = quiet = bytes = 0;
                t0 = now_ms();
                ESP_LOGI(TAG, "tx start t=%lld: opus %d Hz, %d smp/frame (60 ms), pkt max %d", (long long)t0, SR, FRAME, PKT_MAX);
            }
            size_t got = fd_audio_duplex_read(pcm + have, FRAME - have, 100);
            have += (int)got;
            if (!got && (rd_to++ % 20) == 0)
                ESP_LOGW(TAG, "tx: mic read 0 smp (x%u) have=%d/%d", (unsigned)rd_to, have, FRAME);
            if (have < FRAME) continue;
            have = 0;
            int pk = 0;
            int64_t ss = 0;
            for (int i = 0; i < FRAME; i++) {
                int v = pcm[i], a = v < 0 ? -v : v;
                if (a > pk) pk = a;
                ss += (int64_t)v * v;
            }
            int rms = (int)sqrtf((float)(ss / FRAME));
            seq++;
            int n = opus_encode(enc, pcm, FRAME, pkt, PKT_MAX);
            int sr = -2;   /* -2 = khong gui, -1 = bo khung (hang doi day), n = da xep hang gui */
            if (n <= 0) {
                if ((enc_e++ % 20) == 0) ESP_LOGE(TAG, "tx #%u: opus encode err %d (in=%d smp) x%u", (unsigned)seq, n, FRAME, (unsigned)enc_e);
            } else if (xMessageBufferSend(s_tx, pkt, (size_t)n, 0) != (size_t)n) {   /* task gui nghen: BO khung, giu phien */
                sr = -1;
                s_q_drop++;
                if ((snd_e++ % 20) == 0) ESP_LOGW(TAG, "tx #%u: tx queue full, drop %d B x%u (link slow?)", (unsigned)seq, n, (unsigned)snd_e);
            } else {
                sr = n;
                bytes += (uint32_t)n;
            }
            if (pk < 8) {   /* im lang tuyet doi (mic cam / sai kenh): bao khi du 5 khung lien tiep, roi moi 100 khung */
                quiet++;
                if (quiet == 5 || (quiet > 5 && quiet % 100 == 0))
                    ESP_LOGW(TAG, "tx: ZERO audio %u frames in a row (peak=%d) seq=%u", (unsigned)quiet, pk, (unsigned)seq);
            } else quiet = 0;
            if (seq <= 5 || seq % 20 == 0) {
                size_t mb = 0;
                fd_audio_duplex_fill(&mb, NULL);
                ESP_LOGI(TAG, "tx #%u t=%lld in=%d out=%d sent=%d pk=%d rms=%d ring=%uB", (unsigned)seq, (long long)now_ms(), FRAME, n, sr, pk, rms,
                         (unsigned)mb);
            }
            continue;
        }
        if (mic_run) {
            mic_run = false;
            ESP_LOGI(TAG, "tx end t=%lld: %u frames, %u B sent, enc_err=%u q_drop=%u rd_timeout=%u, %d ms", (long long)now_ms(), (unsigned)seq,
                     (unsigned)bytes, (unsigned)enc_e, (unsigned)snd_e, (unsigned)rd_to, (int)(now_ms() - t0));
        }
        have = 0;
        size_t n = xMessageBufferReceive(s_dl, pkt, PKT_MAX, pdMS_TO_TICKS(20));
        if (!n || !s_accept) continue;
        int k = opus_decode(dec, pkt, (opus_int32)n, pcm, DEC_MAX, 0);
        if (k <= 0) continue;
        int off = 0;
        while (off < k && !s_codec_stop && s_accept && !s_mic && !s_dl_flush) {
            size_t w = fd_audio_duplex_write(pcm + off, (size_t)(k - off), 100);
            off += (int)w;
            if (!w && !fd_audio_duplex_is_open()) break;
        }
    }
    if (enc) opus_encoder_destroy(enc);
    if (dec) opus_decoder_destroy(dec);
    free(pcm);
    free(pkt);
    xEventGroupSetBits(s_eg, BIT_CODEC_DONE);
    vTaskSuspend(NULL);   /* ctl xoa task nay (vTaskDeleteWithCaps tu task khac) */
}

/* Gui mic len WS tu task rieng: codec khong bi chan khi lien ket nghen (tieng phat + mic khong giat). Gui that bai KHONG dong phien:
 * thu vien chi ngat khi ghi socket loi / het SEND_MS (lien ket chet that); luc do ctl ket noi lai ngam. */
static void tx_task(void *arg)
{
    (void)arg;
    uint8_t *pkt = heap_caps_malloc(PKT_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pkt) { ESP_LOGE(TAG, "tx: thieu bo nho"); s_codec_stop = true; }
    while (!s_codec_stop) {
        if (s_tx_flush) {
            while (xMessageBufferReceive(s_tx, pkt, PKT_MAX, 0) > 0) { }
            s_tx_flush = false;
        }
        size_t n = xMessageBufferReceive(s_tx, pkt, PKT_MAX, pdMS_TO_TICKS(100));
        if (!n) continue;
        int r = -2;
        int64_t t = now_ms();
        if (xSemaphoreTake(s_ws_mx, pdMS_TO_TICKS(500)) == pdTRUE) {
            if (ws_up()) r = esp_websocket_client_send_bin(s_ws, (const char *)pkt, (int)n, pdMS_TO_TICKS(SEND_MS));
            xSemaphoreGive(s_ws_mx);
        }
        int dt = (int)(now_ms() - t);
        if (r == (int)n) {
            s_tx_ok++;
            s_tx_ok_at = now_ms();
            if (dt >= 300 && (s_tx_slow++ % 5) == 0) ESP_LOGW(TAG, "tx: send cham %d ms (%u B) rssi=%d x%u", dt, (unsigned)n, fd_net_rssi(), (unsigned)s_tx_slow);
        } else if (r == -2) {
            if ((s_tx_drop++ % 50) == 0) ESP_LOGW(TAG, "tx: ws chua san sang, bo khung x%u", (unsigned)s_tx_drop);
        } else {
            s_tx_err++;
            ESP_LOGW(TAG, "tx: send loi %d/%u B sau %d ms rssi=%d x%u", r, (unsigned)n, dt, fd_net_rssi(), (unsigned)s_tx_err);
        }
    }
    free(pkt);
    xEventGroupSetBits(s_eg, BIT_TX_DONE);
    vTaskSuspend(NULL);   /* ctl xoa task nay */
}

/* ---------- cau hinh tu may chu FDict ---------- */

/* ---------- thiet lap tren may (NVS fd/ai_*, do scr_assistant_setup.c ghi) ---------- */

#define PREF_NS        "fd"
#define PREF_NAME_CHARS 24   /* gioi han ten cua may chu xiaozhi (tinh theo ky tu, khong phai byte) */

static bool in_list(const char *v, const char *const *tab, int n)
{
    for (int i = 0; i < n; i++) if (!strcmp(v, tab[i])) return true;
    return false;
}

/* Cat chuoi UTF-8 con toi da maxc ky tu (khong cat giua ky tu nhieu byte). */
static void utf8_trunc(char *s, int maxc)
{
    int c = 0;
    for (char *p = s; *p; p++) {
        if (((unsigned char)*p & 0xC0) == 0x80) continue;   /* byte tiep theo cua ky tu dang dem */
        if (c == maxc) { *p = 0; return; }
        c++;
    }
}

/* Cache thiet lap: VM chi doc/ghi RAM. load/flush cham NVS tu LVGL hoac ctl. */
static const char *const PREF_LANGS[] = {"vi", "en", "fr"};
static const char *const PREF_MODES[] = {"auto", "manual"};
static const char *const PREF_ROLES[] = {"tutor", "friend", "quiz"};

static struct {
    bool ready, dirty;
    uint8_t show_text, setup_done;
    char name[32];
    char lang[8];
    char mode[8];
    char role[8];
} s_prefs;

static void prefs_defaults(void)
{
    memset(&s_prefs, 0, sizeof(s_prefs));
    strlcpy(s_prefs.name, "FDict AI", sizeof(s_prefs.name));
    strlcpy(s_prefs.lang, "vi", sizeof(s_prefs.lang));
    strlcpy(s_prefs.mode, "auto", sizeof(s_prefs.mode));
    strlcpy(s_prefs.role, "tutor", sizeof(s_prefs.role));
}

static void prefs_from_nvs(void)
{
    prefs_defaults();
    nvs_handle_t h;
    char old_name[sizeof(s_prefs.name)] = "";
    esp_err_t oe = nvs_open(PREF_NS, NVS_READONLY, &h);
    if (oe == ESP_OK) {
        size_t n = sizeof(old_name);
        if (nvs_get_str(h, "ai_name", old_name, &n) != ESP_OK) old_name[0] = 0;
        char t[8];
        n = sizeof(t);
        if (nvs_get_str(h, "ai_lang", t, &n) == ESP_OK && in_list(t, PREF_LANGS, 3)) strlcpy(s_prefs.lang, t, sizeof(s_prefs.lang));
        n = sizeof(t);
        if (nvs_get_str(h, "ai_mode", t, &n) == ESP_OK && in_list(t, PREF_MODES, 2)) strlcpy(s_prefs.mode, t, sizeof(s_prefs.mode));
        n = sizeof(t);
        if (nvs_get_str(h, "ai_role", t, &n) == ESP_OK && in_list(t, PREF_ROLES, 3)) strlcpy(s_prefs.role, t, sizeof(s_prefs.role));
        uint8_t u = 0;
        if (nvs_get_u8(h, "ai_show_text", &u) == ESP_OK) s_prefs.show_text = u ? 1 : 0;
        u = 0;
        if (nvs_get_u8(h, "ai_setup_done", &u) == ESP_OK) s_prefs.setup_done = u ? 1 : 0;
        nvs_close(h);
    }
    utf8_trunc(s_prefs.name, PREF_NAME_CHARS);
    /* Ten luon FDict AI: bo qua ai_name da luu, ghi de NVS neu khac. */
    if (strcmp(old_name, s_prefs.name) != 0) {
        if (nvs_open(PREF_NS, NVS_READWRITE, &h) == ESP_OK) {
            (void)nvs_set_str(h, "ai_name", s_prefs.name);
            (void)nvs_commit(h);
            nvs_close(h);
        }
    }
    s_prefs.ready = true;
    s_prefs.dirty = false;
    ESP_LOGI(TAG, "prefs (nvs %s): name=%s lang=%s mode=%s role=%s text=%u done=%u",
             oe == ESP_OK ? "ok" : esp_err_to_name(oe), s_prefs.name, s_prefs.lang, s_prefs.mode, s_prefs.role,
             (unsigned)s_prefs.show_text, (unsigned)s_prefs.setup_done);
}

void fd_assist_prefs_load(void)
{
    if (!s_prefs.ready) prefs_from_nvs();
}

void fd_assist_prefs_flush(void)
{
    if (!s_prefs.ready || !s_prefs.dirty) return;
    nvs_handle_t h;
    if (nvs_open(PREF_NS, NVS_READWRITE, &h) != ESP_OK) return;
    (void)nvs_set_str(h, "ai_name", s_prefs.name);
    (void)nvs_set_str(h, "ai_lang", s_prefs.lang);
    (void)nvs_set_str(h, "ai_mode", s_prefs.mode);
    (void)nvs_set_str(h, "ai_role", s_prefs.role);
    (void)nvs_set_u8(h, "ai_show_text", s_prefs.show_text);
    (void)nvs_set_u8(h, "ai_setup_done", s_prefs.setup_done);
    (void)nvs_commit(h);
    nvs_close(h);
    s_prefs.dirty = false;
}

static void load_prefs(cfg_t *c)
{
    if (!s_prefs.ready) prefs_from_nvs();
    strlcpy(c->name, s_prefs.name, sizeof(c->name));
    strlcpy(c->lang, s_prefs.lang, sizeof(c->lang));
    strlcpy(c->mode, s_prefs.mode, sizeof(c->mode));
    strlcpy(c->role, s_prefs.role, sizeof(c->role));
}

bool fd_assist_config_set(const char *key, const char *val)
{
    if (!key || !s_prefs.ready) return false;
    if (!val) val = "";
    if (!strcmp(key, "name")) return true;   /* ten luon FDict AI, bo qua gia tri luu */
    if (!strcmp(key, "lang")) {
        if (!in_list(val, PREF_LANGS, 3)) return false;
        if (strcmp(s_prefs.lang, val) != 0) { strlcpy(s_prefs.lang, val, sizeof(s_prefs.lang)); s_prefs.dirty = true; }
        return true;
    }
    if (!strcmp(key, "mode")) {
        if (!in_list(val, PREF_MODES, 2)) return false;
        if (strcmp(s_prefs.mode, val) != 0) { strlcpy(s_prefs.mode, val, sizeof(s_prefs.mode)); s_prefs.dirty = true; }
        fd_assist_set_mode(s_prefs.mode);
        return true;
    }
    if (!strcmp(key, "role")) {
        if (!in_list(val, PREF_ROLES, 3)) return false;
        if (strcmp(s_prefs.role, val) != 0) { strlcpy(s_prefs.role, val, sizeof(s_prefs.role)); s_prefs.dirty = true; }
        return true;
    }
    if (!strcmp(key, "show_text")) {
        uint8_t v = (val[0] == '1' || !strcmp(val, "true")) ? 1 : 0;
        if (s_prefs.show_text != v) { s_prefs.show_text = v; s_prefs.dirty = true; }
        return true;
    }
    if (!strcmp(key, "setup_done")) {
        uint8_t v = (val[0] == '1' || !strcmp(val, "true")) ? 1 : 0;
        if (s_prefs.setup_done != v) { s_prefs.setup_done = v; s_prefs.dirty = true; }
        return true;
    }
    return false;
}
static void jcopy(cJSON *j, const char *k, char *dst, size_t cap, const char *def)
{
    const char *v = cJSON_GetStringValue(cJSON_GetObjectItem(j, k));
    strlcpy(dst, v ? v : def, cap);
}

static bool fetch_cfg(void)
{
    if (!fd_net_is_connected()) { fail("wifi"); return false; }
    if (!fd_ota_is_paired()) { fail("pair"); return false; }
    char id[16] = "", body[96];
    fd_ota_get_device_id(id, sizeof(id));
    snprintf(body, sizeof(body), "{\"device_id\":\"%s\"}", id);
    char *resp = heap_caps_malloc(CFG_RESP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!resp) { fail("mem"); return false; }
    int code = fd_ota_api_post_ex("/api/study/ai/config", body, resp, CFG_RESP, false);
    if (code != 200) {
        ESP_LOGW(TAG, "cau hinh: HTTP %d", code);
        free(resp);
        fail(code < 0 ? "net" : code == 401 ? "pair" : code == 404 ? "cfg" : "server");
        return false;
    }
    cJSON *j = cJSON_Parse(resp);
    free(resp);
    if (!j) { fail("server"); return false; }
    bool en = cJSON_IsTrue(cJSON_GetObjectItem(j, "enabled"));
    memset(&s_cfg, 0, sizeof(s_cfg));
    jcopy(j, "ws_url", s_cfg.ws_url, sizeof(s_cfg.ws_url), "");
    jcopy(j, "token", s_cfg.token, sizeof(s_cfg.token), "");
    jcopy(j, "device_id", s_cfg.device, sizeof(s_cfg.device), "");
    jcopy(j, "client_id", s_cfg.client, sizeof(s_cfg.client), "");
    /* may chu chi tra thong tin ket noi; ten / ngon ngu / che do / vai tro la thiet lap tren may (NVS) */
    load_prefs(&s_cfg);
    if (s_mode_ovr[0]) strlcpy(s_cfg.mode, s_mode_ovr, sizeof(s_cfg.mode));   /* fd_assist_set_mode (cache man thiet lap) thang NVS neu NVS ghi loi */
    char reason[16];
    jcopy(j, "reason", reason, sizeof(reason), "off");
    cJSON_Delete(j);
    if (!en) { fail(!strcmp(reason, "disabled") ? "off" : !strcmp(reason, "need_key") ? "need_key" : "cfg"); return false; }
    if (strncmp(s_cfg.ws_url, "ws://", 5) && strncmp(s_cfg.ws_url, "wss://", 6)) { fail("cfg"); return false; }
    if (!s_cfg.device[0] || !s_cfg.client[0]) { fail("cfg"); return false; }
    s_auto = !strcmp(s_cfg.mode, "auto");
    return true;
}

/* ---------- phien ---------- */

/* hello gui xiaozhi-esp32-server: {"type":"hello","version":1,"transport":"websocket","features":{"mcp":false},
 * "audio_params":{...},"assistant":{"name","lang","mode","role"}}. cJSON thoat dau nhay / ky tu dieu khien trong ten. */
static char *build_hello(void)
{
    cJSON *r = cJSON_CreateObject();
    cJSON *feat = cJSON_AddObjectToObject(r, "features");
    cJSON *au = cJSON_AddObjectToObject(r, "audio_params");
    cJSON *as = cJSON_AddObjectToObject(r, "assistant");
    if (!r || !feat || !au || !as) { cJSON_Delete(r); return NULL; }
    cJSON_AddStringToObject(r, "type", "hello");
    cJSON_AddNumberToObject(r, "version", 1);
    cJSON_AddStringToObject(r, "transport", "websocket");
    cJSON_AddBoolToObject(feat, "mcp", false);
    cJSON_AddStringToObject(au, "format", "opus");
    cJSON_AddNumberToObject(au, "sample_rate", SR);
    cJSON_AddNumberToObject(au, "channels", 1);
    cJSON_AddNumberToObject(au, "frame_duration", 60);
    cJSON_AddStringToObject(as, "name", s_cfg.name);
    cJSON_AddStringToObject(as, "lang", s_cfg.lang);
    cJSON_AddStringToObject(as, "mode", s_cfg.mode);
    cJSON_AddStringToObject(as, "role", s_cfg.role);
    char *s = cJSON_PrintUnformatted(r);
    cJSON_Delete(r);
    return s;
}
/* Huy WS (chi goi tu task ctl). Doi s_ws_mx de khong giam len mot lan gui dang chay. */
static void ws_destroy(bool graceful)
{
    xSemaphoreTake(s_ws_mx, portMAX_DELAY);
    esp_websocket_client_handle_t w = s_ws;
    s_ws = NULL;
    xSemaphoreGive(s_ws_mx);
    if (!w) return;
    if (graceful && esp_websocket_client_is_connected(w)) esp_websocket_client_close(w, pdMS_TO_TICKS(1000));
    esp_websocket_client_destroy(w);   /* dung task WS truoc khi giai phong */
}

static bool open_ws(void)
{
    ws_destroy(false);
    char *hdr = heap_caps_malloc(400, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!hdr) { fail("mem"); return false; }
    int n = snprintf(hdr, 400, "Protocol-Version: 1\r\nDevice-Id: %s\r\nClient-Id: %s\r\n", s_cfg.device, s_cfg.client);
    if (s_cfg.token[0] && n > 0 && n < 400) snprintf(hdr + n, 400 - n, "Authorization: Bearer %s\r\n", s_cfg.token);
    esp_websocket_client_config_t c = {
        .uri = s_cfg.ws_url,
        .headers = hdr,
        .buffer_size = 2048,
        .task_stack = 6144,
        .task_prio = 5,
        .task_name = "fd_ai_ws",
        .disable_auto_reconnect = true,
        .network_timeout_ms = 10000,
        .ping_interval_sec = 15,
        .pingpong_timeout_sec = 30,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    xEventGroupClearBits(s_eg, BIT_CONN | BIT_HELLO | BIT_CLOSED);
    s_rx_len = 0;
    esp_websocket_client_handle_t w = esp_websocket_client_init(&c);
    free(hdr);   /* init sao chep header */
    if (!w) { fail("mem"); return false; }
    esp_websocket_register_events(w, WEBSOCKET_EVENT_ANY, ws_evt, NULL);
    if (esp_websocket_client_start(w) != ESP_OK) { esp_websocket_client_destroy(w); fail("net"); return false; }
    xSemaphoreTake(s_ws_mx, portMAX_DELAY);
    s_ws = w;
    xSemaphoreGive(s_ws_mx);
    EventBits_t b = xEventGroupWaitBits(s_eg, BIT_CONN | BIT_CLOSED, pdFALSE, pdFALSE, pdMS_TO_TICKS(CONNECT_MS));
    if (!(b & BIT_CONN)) { fail("server"); return false; }
    char *hello = build_hello();
    if (!hello) { fail("mem"); return false; }
    ESP_LOGI(TAG, "hello -> assistant name=%s lang=%s mode=%s role=%s (%u B)", s_cfg.name, s_cfg.lang, s_cfg.mode, s_cfg.role, (unsigned)strlen(hello));
    bool sent = send_json(hello);
    cJSON_free(hello);
    if (!sent) { fail("server"); return false; }
    b = xEventGroupWaitBits(s_eg, BIT_HELLO | BIT_CLOSED, pdFALSE, pdFALSE, pdMS_TO_TICKS(HELLO_MS));
    if (!(b & BIT_HELLO)) { fail((b & BIT_CLOSED) ? "auth" : "server"); return false; }
    return true;
}

static void close_all(TaskHandle_t codec, TaskHandle_t txh)
{
    s_mic = false;
    s_accept = false;
    if (codec || txh) s_codec_stop = true;
    if (codec) {
        if (xEventGroupWaitBits(s_eg, BIT_CODEC_DONE, pdTRUE, pdFALSE, pdMS_TO_TICKS(3000)) & BIT_CODEC_DONE) {
            vTaskDelay(pdMS_TO_TICKS(5));   /* cho codec vao vTaskSuspend */
            vTaskDeleteWithCaps(codec);
        } else {
            ESP_LOGE(TAG, "codec khong dung: giu task");
        }
    }
    if (txh) {
        if (xEventGroupWaitBits(s_eg, BIT_TX_DONE, pdTRUE, pdFALSE, pdMS_TO_TICKS(SEND_MS + 2000)) & BIT_TX_DONE) {
            vTaskDelay(pdMS_TO_TICKS(5));
            vTaskDeleteWithCaps(txh);
        } else {
            ESP_LOGE(TAG, "tx khong dung: giu task");
        }
    }
    ws_destroy(true);
    fd_audio_duplex_close();
}

static void listen_on(void)
{
    if (s_state == FD_AI_SPEAKING || s_state == FD_AI_THINKING) {
        send_json("{\"type\":\"abort\",\"reason\":\"wake_word_detected\"}");
    }
    dl_flush();
    s_tts_done = false;
    ESP_LOGI(TAG, "listen start t=%lld mode=%s", (long long)now_ms(), s_auto ? "auto" : "manual");
    send_listen("start");
    s_listen_at = now_ms();
    s_mic = true;
    mic_ctl(true);
    set_state(FD_AI_LISTENING);
}

static void listen_off(void)
{
    if (s_state != FD_AI_LISTENING) return;
    s_mic = false;
    mic_ctl(false);
    vTaskDelay(pdMS_TO_TICKS(80));   /* codec gui not khung cuoi */
    tx_drain(600);
    ESP_LOGI(TAG, "listen stop t=%lld (%d ms)", (long long)now_ms(), (int)(now_ms() - s_listen_at));
    send_listen("stop");
    s_think_at = now_ms();
    set_state(FD_AI_THINKING);
}

static void link_log(void)
{
    fd_net_dbg_t d;
    fd_net_dbg_get(&d);
    size_t sp = s_tx ? xMessageBufferSpacesAvailable(s_tx) : TX_BYTES;
    size_t used = sp < (size_t)TX_BYTES ? (size_t)TX_BYTES - sp : 0;
    ESP_LOGI(TAG, "link rssi=%d ws=%d st=%d mic=%d txq=%uB ok=%u slow=%u err=%u drop=%u/%u last_ok=%dms recon=%u wdisc=%u heap=%u", fd_net_rssi(),
             (int)ws_up(), (int)s_state, (int)s_mic, (unsigned)used, (unsigned)s_tx_ok, (unsigned)s_tx_slow, (unsigned)s_tx_err, (unsigned)s_tx_drop,
             (unsigned)s_q_drop, s_tx_ok_at ? (int)(now_ms() - s_tx_ok_at) : -1, (unsigned)s_reconn_n, (unsigned)d.disc_count,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
}

/* WS roi giua phien (Wi-Fi yeu / TCP bi cat): dong gon, mo lai NGAM (trang thai CONNECTING, khong bao loi), nghe tiep o che do auto.
 * Chi goi tu task ctl. false = het cach (Wi-Fi mat qua RECON_WINDOW_MS, may chu tu choi, hoac mat qua nhieu lan) -> ctl bao loi nhu cu. */
static bool reconnect_ws(void)
{
    int64_t t0 = now_ms();
    if (s_recon_ts[s_recon_i] && t0 - s_recon_ts[s_recon_i] < 120000) {
        ESP_LOGW(TAG, "reconnect: qua %d lan trong 120 s, bo cuoc", RECON_BURST);
        return false;
    }
    int prev = s_state;
    ESP_LOGW(TAG, "reconnect: ws mat t=%lld (state=%d rssi=%d wifi=%d), mo lai ngam", (long long)t0, prev, fd_net_rssi(), (int)fd_net_is_connected());
    s_mic = false;
    mic_ctl(false);
    s_accept = false;
    set_state(FD_AI_CONNECTING);
    s_quiet = true;
    bool ok = false;
    for (int k = 0; k < RECON_TRIES && !s_quit && now_ms() - t0 < RECON_WINDOW_MS; k++) {
        ws_destroy(false);
        s_tx_flush = true;
        while (!fd_net_is_connected() && !s_quit && now_ms() - t0 < RECON_WINDOW_MS) vTaskDelay(pdMS_TO_TICKS(200));
        if (s_quit || !fd_net_is_connected()) break;
        if (k) vTaskDelay(pdMS_TO_TICKS(500 * k));
        if (s_quit) break;
        ESP_LOGI(TAG, "reconnect: lan %d t=%lld", k + 1, (long long)now_ms());
        if (open_ws()) { ok = true; break; }
    }
    s_quiet = false;
    if (!ok) {
        ws_destroy(false);
        ESP_LOGW(TAG, "reconnect: that bai sau %d ms", (int)(now_ms() - t0));
        return false;
    }
    s_reconn_n++;
    s_recon_ts[s_recon_i] = now_ms();
    s_recon_i = (s_recon_i + 1) % RECON_BURST;
    ESP_LOGI(TAG, "reconnect: xong sau %d ms (lan %u, rssi=%d)", (int)(now_ms() - t0), (unsigned)s_reconn_n, fd_net_rssi());
    dl_flush();
    s_tts_done = false;
    s_think_at = now_ms();
    set_state(FD_AI_IDLE);
    if (s_auto) listen_on();   /* auto: nghe tiep ngay */
    return true;
}

static void ctl_task(void *arg)
{
    (void)arg;
    TaskHandle_t codec = NULL, txh = NULL;
    wifi_ps_type_t ps = WIFI_PS_NONE;   /* khong tiet kiem dien Wi-Fi khi dang tro chuyen (tre/rot goi) */
    if (esp_wifi_get_ps(&ps) == ESP_OK && ps != WIFI_PS_NONE) {
        esp_wifi_set_ps(WIFI_PS_NONE);
        ESP_LOGW(TAG, "wifi ps %d -> NONE", (int)ps);
    } else ESP_LOGI(TAG, "wifi ps=%d (0 = none)", (int)ps);
    s_tx_ok = s_tx_slow = s_tx_err = s_tx_drop = s_q_drop = s_reconn_n = 0;
    s_tx_ok_at = 0;
    s_quiet = false;
    memset(s_recon_ts, 0, sizeof(s_recon_ts));
    s_recon_i = 0;
    bool ok = fetch_cfg() && !s_quit;
    if (ok) {
        esp_err_t ae = fd_audio_duplex_open();
        ESP_LOGI(TAG, "audio open t=%lld: %s", (long long)now_ms(), esp_err_to_name(ae));
        if (ae != ESP_OK) { fail("audio"); ok = false; }
    }
    int aw = 0;
    for (; ok && aw < 50 && !fd_audio_duplex_is_open(); aw++) vTaskDelay(pdMS_TO_TICKS(20));
    if (ok && !fd_audio_duplex_is_open()) { ESP_LOGE(TAG, "audio not open after %d ms", aw * 20); fail("audio"); ok = false; }
    else if (ok) ESP_LOGI(TAG, "audio ready (%d ms)", aw * 20);
    if (ok) {
        if (!s_dl) s_dl = xMessageBufferCreateWithCaps(DL_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_tx) s_tx = xMessageBufferCreateWithCaps(TX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_dl || !s_tx) { fail("mem"); ok = false; }
    }
    if (ok && !s_quit) {
        xMessageBufferReset(s_dl);
        ok = open_ws() && !s_quit;
    } else ok = false;
    if (ok) {
        s_codec_stop = false;
        s_tx_flush = false;
        xMessageBufferReset(s_tx);
        xEventGroupClearBits(s_eg, BIT_CODEC_DONE | BIT_TX_DONE);
        if (xTaskCreatePinnedToCoreWithCaps(codec_task, "fd_ai_codec", 32 * 1024, NULL, 4, &codec, tskNO_AFFINITY,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
            codec = NULL;
            fail("mem");
            ok = false;
        } else if (xTaskCreatePinnedToCoreWithCaps(tx_task, "fd_ai_tx", 8 * 1024, NULL, 4, &txh, tskNO_AFFINITY,
                                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
            txh = NULL;
            fail("mem");
            ok = false;
        }
    }
    if (ok) {
        set_err("");
        set_state(FD_AI_IDLE);
        ESP_LOGI(TAG, "san sang (%s)", s_auto ? "auto" : "manual");
    }
    bool stop = false;
    int64_t link_at = now_ms();
    while (ok && !stop && !s_quit) {
        cmd_t c;
        if (xQueueReceive(s_q, &c, pdMS_TO_TICKS(100)) == pdTRUE) {
            switch (c.kind) {
            case CMD_LISTEN_ON: listen_on(); break;
            case CMD_LISTEN_OFF:
                if (s_state == FD_AI_LISTENING) {
                    if (s_auto) {   /* auto: dung han, khong cho tra loi */
                        s_mic = false;
                        mic_ctl(false);
                        vTaskDelay(pdMS_TO_TICKS(80));
                        tx_drain(300);
                        send_listen("stop");
                        set_state(FD_AI_IDLE);
                    } else listen_off();
                }
                break;
            case CMD_ABORT:
                if (s_state == FD_AI_SPEAKING || s_state == FD_AI_THINKING) {
                    send_json("{\"type\":\"abort\"}");
                    dl_flush();
                    set_state(FD_AI_IDLE);
                }
                break;
            case CMD_TEXT:
                if (c.text) {
                    if (s_state == FD_AI_LISTENING) { s_mic = false; mic_ctl(false); }
                    if (s_state == FD_AI_SPEAKING) { send_json("{\"type\":\"abort\"}"); dl_flush(); }
                    cJSON *j = cJSON_CreateObject();
                    if (j) {
                        cJSON_AddStringToObject(j, "type", "listen");
                        cJSON_AddStringToObject(j, "state", "detect");
                        cJSON_AddStringToObject(j, "text", c.text);
                        char *s = cJSON_PrintUnformatted(j);
                        if (s && send_json(s)) { s_think_at = now_ms(); s_tts_done = false; set_state(FD_AI_THINKING); }
                        free(s);
                        cJSON_Delete(j);
                    }
                    free(c.text);
                }
                break;
            case CMD_STOP: stop = true; break;
            default: break;
            }
            continue;
        }
        if (!(xEventGroupGetBits(s_eg) & BIT_CONN)) {
            if (reconnect_ws()) continue;
            if (!s_quit) fail(fd_net_is_connected() ? "lost" : "wifi");
            break;
        }
        if (s_codec_stop) { fail("mem"); break; }   /* codec khong khoi tao duoc */
        int st = s_state;
        int64_t t = now_ms();
        if (t - link_at >= LINK_LOG_MS) { link_at = t; link_log(); }
        if (st == FD_AI_SPEAKING && s_tts_done && !fd_audio_duplex_playing() && xMessageBufferIsEmpty(s_dl) == pdTRUE) {
            s_accept = false;
            s_tts_done = false;
            set_state(FD_AI_IDLE);
            if (s_auto) listen_on();   /* auto: tra loi xong thi nghe tiep */
        } else if (st == FD_AI_THINKING && t - s_think_at > THINK_MS) {
            ev_push(FD_AI_EV_ERR, "timeout");
            set_state(FD_AI_IDLE);
        } else if (st == FD_AI_LISTENING && !s_auto && t - s_listen_at > LISTEN_MAX_MS) {
            listen_off();
        }
    }
    ESP_LOGI(TAG, "close t=%lld err=%s", (long long)now_ms(), s_err[0] ? s_err : "-");
    link_log();
    close_all(codec, txh);
    cmd_t c;
    while (xQueueReceive(s_q, &c, 0) == pdTRUE) free(c.text);
    ESP_LOGI(TAG, "dong phien%s%s", s_err[0] ? ": " : "", s_err);
    taskENTER_CRITICAL(&s_mux);
    s_state = s_err[0] ? FD_AI_ERROR : FD_AI_OFF;
    s_active = false;
    taskEXIT_CRITICAL(&s_mux);
    vTaskDelete(NULL);
}

/* ---------- API ---------- */

static bool init_once(void)
{
    if (s_q && s_eg && s_ev_mx && s_ws_mx) return true;
    if (!s_q) s_q = xQueueCreate(8, sizeof(cmd_t));
    if (!s_eg) s_eg = xEventGroupCreate();
    if (!s_ev_mx) s_ev_mx = xSemaphoreCreateMutex();
    if (!s_ws_mx) s_ws_mx = xSemaphoreCreateMutex();
    return s_q && s_eg && s_ev_mx && s_ws_mx;
}

static bool push(uint8_t kind, char *text)
{
    if (!s_active || !s_q) return false;
    cmd_t c = {.kind = kind, .text = text};
    return xQueueSend(s_q, &c, 0) == pdTRUE;
}

void fd_assist_set_mode(const char *mode)
{
    if (mode && (!strcmp(mode, "auto") || !strcmp(mode, "manual"))) strlcpy(s_mode_ovr, mode, sizeof(s_mode_ovr));
    else s_mode_ovr[0] = 0;
}

bool fd_assist_connect(void)
{
    if (!init_once()) return false;
    taskENTER_CRITICAL(&s_mux);
    bool busy = s_active;
    if (!busy) s_active = true;
    taskEXIT_CRITICAL(&s_mux);
    if (busy) return false;
    xQueueReset(s_q);
    xSemaphoreTake(s_ev_mx, portMAX_DELAY);
    s_ev_n = 0;
    s_ev_head = 0;
    xSemaphoreGive(s_ev_mx);
    set_err("");
    s_mic = s_accept = s_tts_done = s_dl_flush = s_quit = false;
    set_state(FD_AI_CONNECTING);
    if (xTaskCreate(ctl_task, "fd_ai_ctl", 8192, NULL, 4, NULL) != pdPASS) {
        fail("mem");
        taskENTER_CRITICAL(&s_mux);
        s_state = FD_AI_ERROR;
        s_active = false;
        taskEXIT_CRITICAL(&s_mux);
        return false;
    }
    return true;
}

void fd_assist_disconnect(void)
{
    if (!s_active) { if (s_state != FD_AI_ERROR) set_state(FD_AI_OFF); return; }
    s_mic = false;
    s_quit = true;   /* ctl dang lay cau hinh / ket noi: dung ngay sau buoc hien tai */
    if (!push(CMD_STOP, NULL)) {   /* hang doi day: van dong (ctl kiem tra lai moi 100 ms qua CMD_STOP sau) */
        vTaskDelay(pdMS_TO_TICKS(20));
        push(CMD_STOP, NULL);
    }
}

bool fd_assist_listen(bool on) { return push(on ? CMD_LISTEN_ON : CMD_LISTEN_OFF, NULL); }
void fd_assist_abort(void) { push(CMD_ABORT, NULL); }

bool fd_assist_text(const char *text)
{
    if (!text || !text[0] || !s_active) return false;
    size_t n = strnlen(text, 300);
    char *t = heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!t) return false;
    memcpy(t, text, n);
    t[n] = 0;
    if (!push(CMD_TEXT, t)) { free(t); return false; }
    return true;
}

fd_ai_state_t fd_assist_state(void) { return (fd_ai_state_t)s_state; }
int fd_assist_level(void) { return s_state == FD_AI_LISTENING ? fd_audio_duplex_level() : 0; }
bool fd_assist_active(void) { return s_active; }

bool fd_assist_poll(int *kind, char *text, size_t cap)
{
    if (!s_ev_mx) return false;
    bool got = false;
    xSemaphoreTake(s_ev_mx, portMAX_DELAY);
    if (s_ev_n > 0) {
        ev_t *e = &s_ev[s_ev_head];
        if (kind) *kind = e->kind;
        if (text && cap) strlcpy(text, e->text, cap);
        s_ev_head = (s_ev_head + 1) % EV_MAX;
        s_ev_n--;
        got = true;
    }
    xSemaphoreGive(s_ev_mx);
    return got;
}

bool fd_assist_config(const char *key, char *out, size_t cap)
{
    if (!key || !out || !cap) return false;
    out[0] = 0;
    if (!strcmp(key, "err")) {
        taskENTER_CRITICAL(&s_mux);
        strlcpy(out, s_err, cap);
        taskEXIT_CRITICAL(&s_mux);
        return true;
    }
    if (!s_prefs.ready) return false;
    if (!strcmp(key, "name")) strlcpy(out, s_prefs.name, cap);
    else if (!strcmp(key, "lang")) strlcpy(out, s_prefs.lang, cap);
    else if (!strcmp(key, "mode")) strlcpy(out, s_prefs.mode, cap);
    else if (!strcmp(key, "role")) strlcpy(out, s_prefs.role, cap);
    else if (!strcmp(key, "show_text")) strlcpy(out, s_prefs.show_text ? "1" : "0", cap);
    else if (!strcmp(key, "setup_done")) strlcpy(out, s_prefs.setup_done ? "1" : "0", cap);
    else return false;
    return true;
}
