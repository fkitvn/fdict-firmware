/* 5.7.0 Tro ly AI (xiaozhi-esp32-server, giao thuc WebSocket v1). Xem fd_assist.h.
 *
 * Task:
 *  - fd_ai_ctl (stack noi 8 KB, song theo phien): lay cau hinh (HTTP POST qua fd_ota), mo luong am thanh, WebSocket,
 *    hello, roi xu ly lenh (nghe / dung / cat / hoi chu / dong). Dong phien: dung codec -> dong WS -> dong luong am thanh.
 *  - fd_ai_codec (stack PSRAM 32 KB): mic 16 kHz PCM 60 ms -> hang doi gui;
 *    PCM 16 kHz da doi tu 24 kHz -> fd_audio_duplex_write. Khong cham flash / NVS / LVGL.
 *  fd_ai_ctl doc NVS fd/ai_name|ai_lang|ai_mode|ai_role (do man thiet lap, scr_assistant_setup.c, ghi) truoc khi mo WebSocket va gui
 *  trong hello: "assistant":{"name","lang","mode","role"} (xiaozhi-esp32-server ap dung theo tung ket noi).
 *  - task cua esp_websocket_client: su kien -> phan tich JSON (stt/llm/tts/hello) -> vong su kien + trang thai;
 *    goi Opus -> MessageBuffer PSRAM (day thi bo goi).
 * Am thanh: firmware moi noi Gemini Live (PCM 16 kHz len, PCM 24 kHz xuong, doi ve 16 kHz).
 * Firmware cu van dung Opus + xiaozhi; ban nay chi con duong Gemini Live. */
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
#include "mbedtls/base64.h"
#include "nvs.h"

static const char *TAG = "fd_ai";

#define SR              16000
#define FRAME           960                 /* 60 ms @ 16 kHz */
#define DEC_MAX         2400                /* toi da 100 ms PCM 24 kHz trong mot goi */
#define PKT_MAX         8192
#define DL_BYTES        (64 * 1024)         /* PCM 16 kHz tai xuong */
#define RX_BYTES        (128 * 1024)        /* mot khung JSON Gemini, ke ca audio base64 */
#define EV_MAX          16
#define CONNECT_MS      15000               /* TLS qua Cloudflare tren Wi-Fi yeu: bat tay co the mat 4-8 s */
#define HELLO_MS        10000
#define THINK_MS        25000
#define LISTEN_MAX_MS   30000               /* nghe thu cong toi da 30 s roi tu gui */
#define CFG_RESP        16384
#define TOOL_RESP       8192
#define TOOL_CANCEL_MAX 8
#define TX_BYTES        (24 * 1024)         /* hang doi PCM mic -> WS. Day thi BO KHUNG, khong dong phien */
#define LIVE_URL_MAX    320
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

typedef enum { CMD_LISTEN_ON = 1, CMD_LISTEN_OFF, CMD_ABORT, CMD_TEXT, CMD_TOOL, CMD_STOP } cmd_kind_t;
typedef struct { uint8_t kind; char *text; } cmd_t;

typedef struct {
    char ws_url[LIVE_URL_MAX];
    char api_key[132];
    char model[48];
    char *prompt;
    char *tools_json;
    char name[32];   /* NVS fd/ai_name */
    char lang[8];    /* NVS fd/ai_lang: vi | en | fr */
    char mode[8];    /* NVS fd/ai_mode: auto | manual */
    char role[8];    /* NVS fd/ai_role: tutor | friend | quiz */
} cfg_t;

typedef struct { int kind; char text[FD_AI_TEXT_MAX]; } ev_t;

static EXT_RAM_BSS_ATTR cfg_t s_cfg;
static EXT_RAM_BSS_ATTR ev_t s_ev[EV_MAX];
static char *s_rxbuf;   /* ghep khung WS bi chia (payload_offset), PSRAM */
static int s_ev_head, s_ev_n;
static SemaphoreHandle_t s_ev_mx;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static volatile int s_state = FD_AI_OFF;
static volatile bool s_active;          /* co task ctl dang song */
static volatile int64_t s_talk_ms;      /* 5.7.6: lan cuoi co hoi thoai (nguoi dung noi / gui chu / bat dau nghe) */
static volatile bool s_mic;             /* codec: dang gui mic */
static volatile bool s_accept;          /* nhan goi am thanh tai xuong */
static volatile bool s_dl_flush;        /* codec: bo goi cu + xa vong phat */
static volatile bool s_codec_stop;
static volatile bool s_tts_done;        /* may chu bao tts stop */
static volatile bool s_auto;
static volatile bool s_quit;           /* man hinh da dong: ctl bo cac buoc con lai */
static volatile int64_t s_think_at, s_listen_at;
static char s_err[16];
/* Khung close gan nhat cua Gemini (task WS ghi, task ctl doc): de nhan ra loi het quota / gioi han tan suat. */
static unsigned s_ws_close_code;
static int s_ws_hs;
static char s_ws_close_reason[124];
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
static char s_heard[FD_AI_TEXT_MAX];
static char s_said[FD_AI_TEXT_MAX];
static EXT_RAM_BSS_ATTR char s_cancel_ids[TOOL_CANCEL_MAX][48];
static int s_cancel_head;
static int s_cancel_n;
static bool push(uint8_t kind, char *text);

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
        ESP_LOGI(TAG, "mic %s t=%lld: %d Hz mono 60 ms pcm, mode=%s state=%d ring=%uB", on ? "ON" : "OFF", (long long)now_ms(), SR,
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
    if (kind == FD_AI_EV_STT) s_talk_ms = now_ms();   /* 5.7.6: nguoi dung dang noi */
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

static void send_activity(bool start)
{
    if (s_auto) {
        if (!start) send_json("{\"realtimeInput\":{\"audioStreamEnd\":true}}");
        return;
    }
    send_json(start ? "{\"realtimeInput\":{\"activityStart\":{}}}" : "{\"realtimeInput\":{\"activityEnd\":{}}}");
}

static void tr_reset(void)
{
    s_heard[0] = 0;
    s_said[0] = 0;
}

static void tr_append(char *dst, size_t cap, const char *chunk)
{
    if (!dst || cap < 2 || !chunk || !chunk[0]) return;
    size_t n = strlen(dst);
    if (n && chunk[0] != ' ' && dst[n - 1] != ' ' && n + 1 < cap) {
        dst[n++] = ' ';
        dst[n] = 0;
    }
    strlcat(dst, chunk, cap);
}

static void dl_flush(void)
{
    s_accept = false;
    s_dl_flush = true;
    fd_audio_duplex_flush();
}

/* ---------- WebSocket ---------- */

static int16_t s_rs_hold[3];
static int s_rs_n;

static void speak_begin(void)
{
    if (s_state == FD_AI_LISTENING) {
        s_mic = false;
        mic_ctl(false);
    }
    s_tts_done = false;
    s_accept = true;
    set_state(FD_AI_SPEAKING);
}

/* Gemini Live tra PCM 24 kHz. Loa may chay 16 kHz: 3 mau vao -> 2 mau ra. */
static void play_pcm24(const uint8_t *pcm, size_t bytes)
{
    if (!s_accept || !s_dl || !pcm || bytes < 2) return;
    const int16_t *in = (const int16_t *)pcm;
    int n = (int)(bytes / 2);
    int16_t out[320];
    int i = 0;
    while (i < n) {
        int o = 0;
        while (s_rs_n && i < n && s_rs_n < 3) s_rs_hold[s_rs_n++] = in[i++];
        if (s_rs_n == 3) {
            out[o++] = s_rs_hold[0];
            out[o++] = (int16_t)(((int)s_rs_hold[1] + (int)s_rs_hold[2]) / 2);
            s_rs_n = 0;
        }
        for (; i + 2 < n && o + 1 < 320; i += 3) {
            out[o++] = in[i];
            out[o++] = (int16_t)(((int)in[i + 1] + (int)in[i + 2]) / 2);
        }
        while (i < n && s_rs_n < 2) s_rs_hold[s_rs_n++] = in[i++];
        if (o > 0) xMessageBufferSend(s_dl, out, (size_t)o * 2, 0);
        if (o == 0 && i >= n) break;
        if (o == 0 && s_rs_n < 3 && i < n) continue;
        if (o == 0) break;
    }
}

static void on_live_audio(const char *b64)
{
    if (!b64 || !b64[0] || !s_accept) return;
    size_t need = 0;
    if (mbedtls_base64_decode(NULL, 0, &need, (const unsigned char *)b64, strlen(b64)) != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) return;
    if (need < 2 || need > 128000) return;
    uint8_t *raw = heap_caps_malloc(need, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!raw) return;
    size_t got = 0;
    if (mbedtls_base64_decode(raw, need, &got, (const unsigned char *)b64, strlen(b64)) == 0 && got >= 2) play_pcm24(raw, got);
    free(raw);
}

static void tool_cancel_clear(void)
{
    taskENTER_CRITICAL(&s_mux);
    s_cancel_head = 0;
    s_cancel_n = 0;
    taskEXIT_CRITICAL(&s_mux);
}

static void tool_cancel_add(const char *id)
{
    if (!id || !id[0]) return;
    taskENTER_CRITICAL(&s_mux);
    int idx = (s_cancel_head + s_cancel_n) % TOOL_CANCEL_MAX;
    if (s_cancel_n == TOOL_CANCEL_MAX) {
        s_cancel_head = (s_cancel_head + 1) % TOOL_CANCEL_MAX;
    } else {
        s_cancel_n++;
    }
    strlcpy(s_cancel_ids[idx], id, sizeof(s_cancel_ids[idx]));
    taskEXIT_CRITICAL(&s_mux);
}

static bool tool_is_cancelled(const char *id)
{
    if (!id || !id[0]) return false;
    bool found = false;
    taskENTER_CRITICAL(&s_mux);
    for (int i = 0; i < s_cancel_n; i++) {
        int idx = (s_cancel_head + i) % TOOL_CANCEL_MAX;
        if (!strcmp(s_cancel_ids[idx], id)) { found = true; break; }
    }
    taskEXIT_CRITICAL(&s_mux);
    return found;
}

static void on_text(const char *buf, int len)
{
    cJSON *j = cJSON_ParseWithLength(buf, (size_t)len);
    if (!j) return;
    if (cJSON_GetObjectItem(j, "setupComplete")) {
        ESP_LOGI(TAG, "gemini setup ok t=%lld", (long long)now_ms());
        xEventGroupSetBits(s_eg, BIT_HELLO);
        cJSON_Delete(j);
        return;
    }
    if (cJSON_GetObjectItem(j, "goAway")) {
        ESP_LOGW(TAG, "gemini goAway");
        cJSON_Delete(j);
        return;
    }
    cJSON *tc_cancel = cJSON_GetObjectItem(j, "toolCallCancellation");
    if (tc_cancel) {
        cJSON *ids = cJSON_GetObjectItem(tc_cancel, "ids");
        if (cJSON_IsArray(ids)) {
            cJSON *it = NULL;
            cJSON_ArrayForEach(it, ids) {
                const char *cid = cJSON_GetStringValue(it);
                if (cid && cid[0]) {
                    tool_cancel_add(cid);
                    ESP_LOGI(TAG, "tool cancel id=%s", cid);
                }
            }
        }
        cJSON_Delete(j);
        return;
    }
    cJSON *tc = cJSON_GetObjectItem(j, "toolCall");
    if (tc) {
        cJSON *fcs = cJSON_GetObjectItem(tc, "functionCalls");
        if (cJSON_IsArray(fcs) && cJSON_GetArraySize(fcs) > 0) {
            char *raw = cJSON_PrintUnformatted(fcs);
            if (raw) {
                size_t rn = strlen(raw);
                char *copy = heap_caps_malloc(rn + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (copy) {
                    memcpy(copy, raw, rn + 1);
                    if (!push(CMD_TOOL, copy)) {
                        ESP_LOGW(TAG, "tool queue full");
                        free(copy);
                    }
                }
                cJSON_free(raw);
            }
        }
        s_think_at = now_ms();
        if (s_state == FD_AI_LISTENING) {
            s_mic = false;
            mic_ctl(false);
            set_state(FD_AI_THINKING);
        }
        cJSON_Delete(j);
        return;
    }
    cJSON *sc = cJSON_GetObjectItem(j, "serverContent");
    if (sc) {
        cJSON *interim = cJSON_GetObjectItem(sc, "interimInputTranscription");
        const char *partial = interim ? cJSON_GetStringValue(cJSON_GetObjectItem(interim, "text")) : NULL;
        if (partial && partial[0]) ev_push(FD_AI_EV_STT, partial);
        cJSON *in_tr = cJSON_GetObjectItem(sc, "inputTranscription");
        const char *heard = in_tr ? cJSON_GetStringValue(cJSON_GetObjectItem(in_tr, "text")) : NULL;
        if (heard && heard[0]) {
            tr_append(s_heard, sizeof(s_heard), heard);
            ESP_LOGI(TAG, "stt: %s", s_heard);
            ev_push(FD_AI_EV_STT, s_heard);
        }
        cJSON *out_tr = cJSON_GetObjectItem(sc, "outputTranscription");
        const char *said = out_tr ? cJSON_GetStringValue(cJSON_GetObjectItem(out_tr, "text")) : NULL;
        if (said && said[0]) {
            tr_append(s_said, sizeof(s_said), said);
            ev_push(FD_AI_EV_TTS, s_said);
            if (s_state == FD_AI_LISTENING) {
                s_mic = false;
                mic_ctl(false);
                s_think_at = now_ms();
                set_state(FD_AI_THINKING);
            }
        }
        if (cJSON_IsTrue(cJSON_GetObjectItem(sc, "interrupted"))) {
            dl_flush();
            s_rs_n = 0;
        }
        cJSON *turn = cJSON_GetObjectItem(sc, "modelTurn");
        cJSON *parts = turn ? cJSON_GetObjectItem(turn, "parts") : NULL;
        if (cJSON_IsArray(parts)) {
            cJSON *part = NULL;
            cJSON_ArrayForEach(part, parts) {
                cJSON *inline_data = cJSON_GetObjectItem(part, "inlineData");
                const char *b64 = inline_data ? cJSON_GetStringValue(cJSON_GetObjectItem(inline_data, "data")) : NULL;
                if (b64 && b64[0]) {
                    if (s_state != FD_AI_SPEAKING) speak_begin();
                    on_live_audio(b64);
                }
            }
        }
        if (cJSON_IsTrue(cJSON_GetObjectItem(sc, "turnComplete"))) {
            s_tts_done = true;
            s_said[0] = 0;
        }
    }
    cJSON_Delete(j);
}

/* ---------- loi het quota / gioi han tan suat tu Gemini ---------- */
static char lc_ascii(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }

static const char *ci_find(const char *hay, const char *needle)
{
    size_t n = strlen(needle);
    for (const char *p = hay; *p; p++) {
        size_t i = 0;
        while (i < n && p[i] && lc_ascii(p[i]) == lc_ascii(needle[i])) i++;
        if (i == n) return p;
    }
    return NULL;
}

static void ws_close_reset(void)
{
    taskENTER_CRITICAL(&s_mux);
    s_ws_close_code = 0;
    s_ws_hs = 0;
    s_ws_close_reason[0] = 0;
    taskEXIT_CRITICAL(&s_mux);
}

/* Doc so + don vi (s/m/h, mac dinh giay) ngay sau vi tri p; 0 neu khong co so. Lam tron len. */
static int wait_seconds_at(const char *p)
{
    while (*p == ' ' || *p == ':' || *p == '=' || *p == '\t' || *p == '"') p++;
    if (*p < '0' || *p > '9') return 0;
    double v = 0;
    while (*p >= '0' && *p <= '9') { v = v * 10 + (*p - '0'); if (v > 1e7) v = 1e7; p++; }
    if (*p == '.' && p[1] >= '0' && p[1] <= '9') {
        double f = 0.1;
        p++;
        while (*p >= '0' && *p <= '9') { v += (*p - '0') * f; f /= 10; p++; }
    }
    while (*p == ' ') p++;
    char u = lc_ascii(*p);
    char u2 = p[1] ? lc_ascii(p[1]) : 0;
    double mul = 1;
    if (u == 'h') mul = 3600;
    else if (u == 'd') mul = 86400;
    else if (u == 'm') mul = (u2 == 's') ? 0.001 : 60;
    int sec = (int)(v * mul + 0.999);
    if (sec > 604800) sec = 604800;
    return sec > 0 ? sec : 0;
}

/* Tim thoi gian cho trong ly do close: "retry in 42s", "retryDelay: 42s", "Retry-After: 30", "after 2m", "wait 1h". */
static int quota_wait_seconds(const char *reason)
{
    static const char *const keys[] = { "retry-after", "retrydelay", "retry delay", "retry in", "retry after",
                                        "try again in", "wait ", "after " };
    for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
        const char *p = ci_find(reason, keys[k]);
        while (p) {
            int s = wait_seconds_at(p + strlen(keys[k]));
            if (s > 0) return s;
            p = ci_find(p + 1, keys[k]);
        }
    }
    return 0;
}

/* true neu lan dong WS gan nhat la do het quota / gioi han tan suat; ghi "quota" hoac "quota:<giay>" vao out. */
static bool quota_err(char *out, size_t cap)
{
    char reason[sizeof(s_ws_close_reason)];
    taskENTER_CRITICAL(&s_mux);
    unsigned code = s_ws_close_code;
    int hs = s_ws_hs;
    strlcpy(reason, s_ws_close_reason, sizeof(reason));
    taskEXIT_CRITICAL(&s_mux);
    bool quota = hs == 429 || code == 1013;
    static const char *const words[] = { "quota", "rate limit", "rate-limit", "ratelimit", "resource_exhausted",
                                         "resource exhausted", "exceeded", "too many requests" };
    for (size_t i = 0; !quota && i < sizeof(words) / sizeof(words[0]); i++) quota = ci_find(reason, words[i]) != NULL;
    if (!quota) return false;
    int sec = quota_wait_seconds(reason);
    if (sec > 0) snprintf(out, cap, "quota:%d", sec);
    else strlcpy(out, "quota", cap);
    ESP_LOGW(TAG, "gemini quota/rate limit (close %u, hs %d) -> %s", code, hs, out);
    return true;
}
static void ws_evt(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg; (void)base;
    esp_websocket_event_data_t *d = data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED: ESP_LOGI(TAG, "ws connected t=%lld", (long long)now_ms()); xEventGroupSetBits(s_eg, BIT_CONN); break;
    case WEBSOCKET_EVENT_ERROR:
        if (d && d->error_handle.esp_ws_handshake_status_code > 0) {
            taskENTER_CRITICAL(&s_mux);
            s_ws_hs = d->error_handle.esp_ws_handshake_status_code;
            taskEXIT_CRITICAL(&s_mux);
        }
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
        if (op == 0x08) {
            if (d->data_len >= 2) {
                unsigned code = ((unsigned)(uint8_t)d->data_ptr[0] << 8) | (uint8_t)d->data_ptr[1];
                int rlen = d->data_len - 2;
                ESP_LOGW(TAG, "ws close %u: %.*s", code, rlen > 120 ? 120 : rlen, rlen > 0 ? d->data_ptr + 2 : "");
                taskENTER_CRITICAL(&s_mux);
                s_ws_close_code = code;
                int qn = rlen > 0 ? rlen : 0;
                if (qn > (int)sizeof(s_ws_close_reason) - 1) qn = (int)sizeof(s_ws_close_reason) - 1;
                if (qn > 0) memcpy(s_ws_close_reason, d->data_ptr + 2, (size_t)qn);
                s_ws_close_reason[qn] = 0;
                taskEXIT_CRITICAL(&s_mux);
            }
            break;
        }
        if (op == 0x09 || op == 0x0A) break;   /* ping / pong */
        if (d->payload_offset == 0) { s_rx_op = op ? op : s_rx_op; s_rx_len = 0; }
        if (!s_rxbuf || d->payload_len > RX_BYTES || s_rx_len + d->data_len > RX_BYTES) { s_rx_len = -1; break; }
        if (s_rx_len < 0) break;
        memcpy(s_rxbuf + s_rx_len, d->data_ptr, d->data_len);
        s_rx_len += d->data_len;
        if (d->payload_offset + d->data_len < d->payload_len) break;   /* con phan sau */
        if (s_rx_op == 0x01 || s_rx_op == 0x02) on_text(s_rxbuf, s_rx_len);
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
    int16_t *pcm = heap_caps_malloc(FRAME * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *pkt = heap_caps_malloc(PKT_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm || !pkt) {
        ESP_LOGE(TAG, "codec: thieu bo nho");
        s_codec_stop = true;
    }
    int have = 0;
    bool mic_run = false;
    uint32_t seq = 0, snd_e = 0, rd_to = 0, quiet = 0, bytes = 0;
    int64_t t0 = 0;
    while (!s_codec_stop) {
        if (s_dl_flush) {
            s_dl_flush = false;
            if (s_dl) xMessageBufferReset(s_dl);
            s_rs_n = 0;
        }
        if (s_mic && pcm) {
            if (!mic_run) {
                mic_run = true;
                seq = snd_e = rd_to = quiet = bytes = 0;
                t0 = now_ms();
                ESP_LOGI(TAG, "tx start t=%lld: pcm %d Hz, %d smp/frame (60 ms)", (long long)t0, SR, FRAME);
            }
            size_t got = fd_audio_duplex_read(pcm + have, FRAME - have, 100);
            have += (int)got;
            if (!got && (rd_to++ % 20) == 0)
                ESP_LOGW(TAG, "tx: mic read 0 smp (x%u) have=%d/%d", (unsigned)rd_to, have, FRAME);
            if (have < FRAME) continue;
            have = 0;
            int pk = 0;
            for (int i = 0; i < FRAME; i++) {
                int v = pcm[i], a = v < 0 ? -v : v;
                if (a > pk) pk = a;
            }
            seq++;
            size_t n = (size_t)FRAME * 2;
            int sr = -2;
            if (xMessageBufferSend(s_tx, pcm, n, 0) != n) {
                sr = -1;
                s_q_drop++;
                if ((snd_e++ % 20) == 0) ESP_LOGW(TAG, "tx #%u: tx queue full, drop %u B x%u", (unsigned)seq, (unsigned)n, (unsigned)snd_e);
            } else {
                sr = (int)n;
                bytes += (uint32_t)n;
            }
            if (pk < 8) {
                quiet++;
                if (quiet == 5 || (quiet > 5 && quiet % 100 == 0))
                    ESP_LOGW(TAG, "tx: ZERO audio %u frames in a row (peak=%d) seq=%u", (unsigned)quiet, pk, (unsigned)seq);
            } else quiet = 0;
            if (seq <= 5 || seq % 20 == 0) {
                size_t mb = 0;
                fd_audio_duplex_fill(&mb, NULL);
                ESP_LOGI(TAG, "tx #%u t=%lld pcm=%u sent=%d pk=%d ring=%uB", (unsigned)seq, (long long)now_ms(), (unsigned)n, sr, pk, (unsigned)mb);
            }
            continue;
        }
        if (mic_run) {
            mic_run = false;
            ESP_LOGI(TAG, "tx end t=%lld: %u frames, %u B, q_drop=%u rd_timeout=%u, %d ms", (long long)now_ms(), (unsigned)seq,
                     (unsigned)bytes, (unsigned)snd_e, (unsigned)rd_to, (int)(now_ms() - t0));
        }
        have = 0;
        if (!pkt || !s_dl) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        size_t n = xMessageBufferReceive(s_dl, pkt, PKT_MAX, pdMS_TO_TICKS(20));
        if (!n || !s_accept) continue;
        int k = (int)(n / 2);
        int16_t *play = (int16_t *)pkt;
        int off = 0;
        while (off < k && !s_codec_stop && s_accept && !s_mic && !s_dl_flush) {
            size_t w = fd_audio_duplex_write(play + off, (size_t)(k - off), 100);
            off += (int)w;
            if (!w && !fd_audio_duplex_is_open()) break;
        }
    }
    free(pcm);
    free(pkt);
    xEventGroupSetBits(s_eg, BIT_CODEC_DONE);
    vTaskSuspend(NULL);
}

/* Gui mic len WS tu task rieng: codec khong bi chan khi lien ket nghen (tieng phat + mic khong giat). Gui that bai KHONG dong phien:
 * thu vien chi ngat khi ghi socket loi / het SEND_MS (lien ket chet that); luc do ctl ket noi lai ngam. */
static bool send_live_pcm(const uint8_t *pcm, size_t n)
{
    size_t b64_len = 0;
    mbedtls_base64_encode(NULL, 0, &b64_len, pcm, n);
    char *b64 = heap_caps_malloc(b64_len + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!b64) return false;
    size_t wrote = 0;
    if (mbedtls_base64_encode((unsigned char *)b64, b64_len + 1, &wrote, pcm, n) != 0) {
        free(b64);
        return false;
    }
    b64[wrote] = 0;
    size_t cap = wrote + 96;
    char *msg = heap_caps_malloc(cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!msg) {
        free(b64);
        return false;
    }
    int m = snprintf(msg, cap, "{\"realtimeInput\":{\"audio\":{\"data\":\"%s\",\"mimeType\":\"audio/pcm;rate=16000\"}}}", b64);
    free(b64);
    bool ok = m > 0 && send_json(msg);
    free(msg);
    return ok;
}

static void tx_task(void *arg)
{
    (void)arg;
    uint8_t *pkt = heap_caps_malloc(PKT_MAX, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pkt) { ESP_LOGE(TAG, "tx: thieu bo nho"); s_codec_stop = true; }
    while (!s_codec_stop) {
        if (s_tx_flush) {
            while (s_tx && xMessageBufferReceive(s_tx, pkt, PKT_MAX, 0) > 0) { }
            s_tx_flush = false;
        }
        size_t n = s_tx ? xMessageBufferReceive(s_tx, pkt, PKT_MAX, pdMS_TO_TICKS(100)) : 0;
        if (!n) continue;
        int64_t t = now_ms();
        bool ok = send_live_pcm(pkt, n);
        int dt = (int)(now_ms() - t);
        if (ok) {
            s_tx_ok++;
            s_tx_ok_at = now_ms();
            if (dt >= 300 && (s_tx_slow++ % 5) == 0) ESP_LOGW(TAG, "tx: send cham %d ms (%u B) rssi=%d x%u", dt, (unsigned)n, fd_net_rssi(), (unsigned)s_tx_slow);
        } else if (!ws_up()) {
            if ((s_tx_drop++ % 50) == 0) ESP_LOGW(TAG, "tx: ws chua san sang, bo khung x%u", (unsigned)s_tx_drop);
        } else {
            s_tx_err++;
            ESP_LOGW(TAG, "tx: send loi %u B sau %d ms rssi=%d x%u", (unsigned)n, dt, fd_net_rssi(), (unsigned)s_tx_err);
        }
    }
    free(pkt);
    xEventGroupSetBits(s_eg, BIT_TX_DONE);
    vTaskSuspend(NULL);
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

static void cfg_wipe(void)
{
    if (s_cfg.prompt) {
        memset(s_cfg.prompt, 0, strlen(s_cfg.prompt));
        free(s_cfg.prompt);
        s_cfg.prompt = NULL;
    }
    if (s_cfg.tools_json) {
        free(s_cfg.tools_json);
        s_cfg.tools_json = NULL;
    }
    memset(s_cfg.api_key, 0, sizeof(s_cfg.api_key));
    memset(s_cfg.ws_url, 0, sizeof(s_cfg.ws_url));
}

static bool key_ok(const char *k)
{
    size_t n = k ? strlen(k) : 0;
    if (n < 20 || n > 128) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)k[i];
        if (c < 0x21 || c > 0x7e) return false;
    }
    return true;
}

static bool fetch_cfg(void)
{
    if (!fd_net_is_connected()) { fail("wifi"); return false; }
    if (!fd_ota_is_paired()) { fail("pair"); return false; }
    cfg_wipe();
    memset(&s_cfg, 0, sizeof(s_cfg));
    load_prefs(&s_cfg);
    if (s_mode_ovr[0]) strlcpy(s_cfg.mode, s_mode_ovr, sizeof(s_cfg.mode));
    char id[16] = "", body[192];
    fd_ota_get_device_id(id, sizeof(id));
    snprintf(body, sizeof(body), "{\"device_id\":\"%s\",\"protocol\":\"gemini_live\",\"lang\":\"%s\",\"role\":\"%s\"}", id, s_cfg.lang, s_cfg.role);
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
    memset(resp, 0, CFG_RESP);
    free(resp);
    if (!j) { fail("server"); return false; }
    bool en = cJSON_IsTrue(cJSON_GetObjectItem(j, "enabled"));
    jcopy(j, "api_key", s_cfg.api_key, sizeof(s_cfg.api_key), "");
    jcopy(j, "model", s_cfg.model, sizeof(s_cfg.model), "gemini-live-1");
    const char *prompt = cJSON_GetStringValue(cJSON_GetObjectItem(j, "prompt"));
    if (prompt && prompt[0]) {
        size_t n = strlen(prompt);
        s_cfg.prompt = heap_caps_malloc(n + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_cfg.prompt) memcpy(s_cfg.prompt, prompt, n + 1);
    }
    cJSON *tools = cJSON_GetObjectItem(j, "tools");
    if (cJSON_IsArray(tools) && cJSON_GetArraySize(tools) > 0) {
        char *ts = cJSON_PrintUnformatted(tools);
        if (ts) {
            size_t tn = strlen(ts);
            s_cfg.tools_json = heap_caps_malloc(tn + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (s_cfg.tools_json) memcpy(s_cfg.tools_json, ts, tn + 1);
            cJSON_free(ts);
        }
    }
    char reason[16];
    jcopy(j, "reason", reason, sizeof(reason), "off");
    cJSON_Delete(j);
    if (!en) { fail(!strcmp(reason, "disabled") ? "off" : !strcmp(reason, "need_key") ? "need_key" : "cfg"); return false; }
    if (!key_ok(s_cfg.api_key) || !s_cfg.model[0]) { fail("cfg"); return false; }
    int un = snprintf(s_cfg.ws_url, sizeof(s_cfg.ws_url),
                      "wss://generativelanguage.googleapis.com/ws/google.ai.generativelanguage.v1beta.GenerativeService.BidiGenerateContent?key=%s",
                      s_cfg.api_key);
    if (un <= 0 || un >= (int)sizeof(s_cfg.ws_url)) { fail("cfg"); return false; }
    s_auto = !strcmp(s_cfg.mode, "auto");
    ESP_LOGI(TAG, "cau hinh gemini live model=%s lang=%s role=%s", s_cfg.model, s_cfg.lang, s_cfg.role);
    return true;
}

/* ---------- phien ---------- */

static char *build_setup(void)
{
    cJSON *r = cJSON_CreateObject();
    cJSON *setup = r ? cJSON_AddObjectToObject(r, "setup") : NULL;
    cJSON *gen = setup ? cJSON_AddObjectToObject(setup, "generationConfig") : NULL;
    cJSON *mods = gen ? cJSON_AddArrayToObject(gen, "responseModalities") : NULL;
    cJSON *sys = setup ? cJSON_AddObjectToObject(setup, "systemInstruction") : NULL;
    cJSON *parts = sys ? cJSON_AddArrayToObject(sys, "parts") : NULL;
    cJSON *part = parts ? cJSON_CreateObject() : NULL;
    if (!r || !setup || !gen || !mods || !sys || !parts || !part) {
        cJSON_Delete(part);
        cJSON_Delete(r);
        return NULL;
    }
    char model[64];
    snprintf(model, sizeof(model), "models/%s", s_cfg.model[0] ? s_cfg.model : "gemini-live-1");
    cJSON_AddStringToObject(setup, "model", model);
    cJSON_AddItemToArray(mods, cJSON_CreateString("AUDIO"));
    cJSON_AddStringToObject(part, "text", s_cfg.prompt ? s_cfg.prompt : "You are FDict AI.");
    cJSON_AddItemToArray(parts, part);
    cJSON_AddObjectToObject(setup, "inputAudioTranscription");
    cJSON_AddObjectToObject(setup, "outputAudioTranscription");
    if (!s_auto) {
        cJSON *rt = cJSON_AddObjectToObject(setup, "realtimeInputConfig");
        cJSON *vad = rt ? cJSON_AddObjectToObject(rt, "automaticActivityDetection") : NULL;
        if (vad) cJSON_AddBoolToObject(vad, "disabled", true);
    }
    if (s_cfg.tools_json && s_cfg.tools_json[0]) {
        cJSON *decls = cJSON_Parse(s_cfg.tools_json);
        if (cJSON_IsArray(decls) && cJSON_GetArraySize(decls) > 0) {
            cJSON *tools = cJSON_AddArrayToObject(setup, "tools");
            cJSON *tobj = tools ? cJSON_CreateObject() : NULL;
            if (tobj) {
                cJSON_AddItemToObject(tobj, "functionDeclarations", decls);
                cJSON_AddItemToArray(tools, tobj);
            } else {
                cJSON_Delete(decls);
            }
        } else {
            cJSON_Delete(decls);
        }
    }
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
    if (!s_rxbuf) {
        s_rxbuf = heap_caps_malloc(RX_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_rxbuf) { fail("mem"); return false; }
    }
    esp_websocket_client_config_t c = {
        .uri = s_cfg.ws_url,
        .buffer_size = 8192,
        .task_stack = 8192,
        .task_prio = 5,
        .task_name = "fd_ai_ws",
        .disable_auto_reconnect = true,
        .network_timeout_ms = 10000,
        .ping_interval_sec = 15,
        .pingpong_timeout_sec = 30,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    xEventGroupClearBits(s_eg, BIT_CONN | BIT_HELLO | BIT_CLOSED);
    ws_close_reset();
    s_rx_len = 0;
    tool_cancel_clear();
    esp_websocket_client_handle_t w = esp_websocket_client_init(&c);
    if (!w) { fail("mem"); return false; }
    esp_websocket_register_events(w, WEBSOCKET_EVENT_ANY, ws_evt, NULL);
    if (esp_websocket_client_start(w) != ESP_OK) { esp_websocket_client_destroy(w); fail("net"); return false; }
    xSemaphoreTake(s_ws_mx, portMAX_DELAY);
    s_ws = w;
    xSemaphoreGive(s_ws_mx);
    EventBits_t b = xEventGroupWaitBits(s_eg, BIT_CONN | BIT_CLOSED, pdFALSE, pdFALSE, pdMS_TO_TICKS(CONNECT_MS));
    if (!(b & BIT_CONN)) {
        char q[16];
        fail(quota_err(q, sizeof(q)) ? q : "server");
        return false;
    }
    char *setup = build_setup();
    if (!setup) { fail("mem"); return false; }
    ESP_LOGI(TAG, "setup gemini lang=%s mode=%s role=%s (%u B)", s_cfg.lang, s_cfg.mode, s_cfg.role, (unsigned)strlen(setup));
    bool sent = send_json(setup);
    memset(setup, 0, strlen(setup));
    cJSON_free(setup);
    if (!sent) { fail("server"); return false; }
    b = xEventGroupWaitBits(s_eg, BIT_HELLO | BIT_CLOSED, pdFALSE, pdFALSE, pdMS_TO_TICKS(HELLO_MS));
    if (!(b & BIT_HELLO)) {
        char q[16];
        if ((b & BIT_CLOSED) && quota_err(q, sizeof(q))) fail(q);
        else fail((b & BIT_CLOSED) ? "auth" : "server");
        return false;
    }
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
    cfg_wipe();
}

static void listen_on(void)
{
    if (s_state == FD_AI_SPEAKING || s_state == FD_AI_THINKING) dl_flush();
    s_tts_done = false;
    ESP_LOGI(TAG, "listen start t=%lld mode=%s", (long long)now_ms(), s_auto ? "auto" : "manual");
    if (!s_auto) s_talk_ms = now_ms();   /* 5.7.6: nhan de noi (auto tu nghe lai nen khong tinh) */
    send_activity(true);
    tr_reset();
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
    send_activity(false);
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

static void run_tool_calls(const char *calls_json)
{
    if (!calls_json || !calls_json[0] || s_quit) return;
    cJSON *calls = cJSON_Parse(calls_json);
    if (!cJSON_IsArray(calls)) { cJSON_Delete(calls); return; }
    char *resp_buf = heap_caps_malloc(TOOL_RESP, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    cJSON *root = cJSON_CreateObject();
    cJSON *tr = root ? cJSON_AddObjectToObject(root, "toolResponse") : NULL;
    cJSON *resps = tr ? cJSON_AddArrayToObject(tr, "functionResponses") : NULL;
    if (!resp_buf || !resps) {
        free(resp_buf);
        cJSON_Delete(root);
        cJSON_Delete(calls);
        return;
    }
    char dev_id[16] = "";
    fd_ota_get_device_id(dev_id, sizeof(dev_id));
    s_think_at = now_ms();
    cJSON *fc = NULL;
    cJSON_ArrayForEach(fc, calls) {
        if (s_quit) break;
        const char *id = cJSON_GetStringValue(cJSON_GetObjectItem(fc, "id"));
        const char *name = cJSON_GetStringValue(cJSON_GetObjectItem(fc, "name"));
        if (!name || !name[0]) continue;
        if (id && tool_is_cancelled(id)) {
            ESP_LOGI(TAG, "tool skip cancelled %s (%s)", name, id);
            continue;
        }
        cJSON *req = cJSON_CreateObject();
        if (!req) continue;
        cJSON_AddStringToObject(req, "device_id", dev_id);
        cJSON_AddStringToObject(req, "name", name);
        cJSON *args = cJSON_GetObjectItem(fc, "args");
        if (cJSON_IsObject(args)) {
            cJSON *dup = cJSON_Duplicate(args, 1);
            if (dup) cJSON_AddItemToObject(req, "args", dup);
        } else {
            cJSON_AddObjectToObject(req, "args");
        }
        char *body = cJSON_PrintUnformatted(req);
        cJSON_Delete(req);
        if (!body) continue;
        resp_buf[0] = 0;
        int code = fd_ota_api_post_ex("/api/study/ai/tool", body, resp_buf, TOOL_RESP, false);
        cJSON_free(body);
        s_think_at = now_ms();
        ESP_LOGI(TAG, "tool %s -> HTTP %d", name, code);
        if (s_quit || (id && tool_is_cancelled(id))) continue;
        cJSON *parsed = resp_buf[0] ? cJSON_Parse(resp_buf) : NULL;
        cJSON *resp_obj = NULL;
        if (code == 200 && cJSON_IsObject(parsed)) {
            resp_obj = parsed;
        } else if (cJSON_IsObject(parsed) && cJSON_GetObjectItem(parsed, "error")) {
            resp_obj = parsed;
        } else {
            cJSON_Delete(parsed);
            resp_obj = cJSON_CreateObject();
            if (resp_obj) {
                char err[32];
                snprintf(err, sizeof(err), code < 0 ? "network_error" : "http_%d", code);
                cJSON_AddStringToObject(resp_obj, "error", err);
            }
        }
        cJSON *fr = resp_obj ? cJSON_CreateObject() : NULL;
        if (fr) {
            if (id && id[0]) cJSON_AddStringToObject(fr, "id", id);
            cJSON_AddStringToObject(fr, "name", name);
            cJSON_AddItemToObject(fr, "response", resp_obj);
            cJSON_AddItemToArray(resps, fr);
        } else {
            cJSON_Delete(resp_obj);
        }
    }
    free(resp_buf);
    int n_out = cJSON_GetArraySize(resps);
    if (n_out > 0 && !s_quit) {
        char *out = cJSON_PrintUnformatted(root);
        if (out) {
            bool ok = send_json(out);
            cJSON_free(out);
            s_think_at = now_ms();
            ESP_LOGI(TAG, "toolResponse sent ok=%d n=%d", (int)ok, n_out);
        }
    }
    cJSON_Delete(root);
    cJSON_Delete(calls);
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
                        send_activity(false);
                        set_state(FD_AI_IDLE);
                    } else listen_off();
                }
                break;
            case CMD_ABORT:
                if (s_state == FD_AI_SPEAKING || s_state == FD_AI_THINKING) {
                    dl_flush();
                    s_accept = false;
                    set_state(FD_AI_IDLE);
                }
                break;
            case CMD_TEXT:
                if (c.text) {
                    if (s_state == FD_AI_LISTENING) { s_mic = false; mic_ctl(false); }
                    if (s_state == FD_AI_SPEAKING) dl_flush();
                    cJSON *j = cJSON_CreateObject();
                    cJSON *rt = j ? cJSON_AddObjectToObject(j, "realtimeInput") : NULL;
                    if (rt) cJSON_AddStringToObject(rt, "text", c.text);
                    char *s = j ? cJSON_PrintUnformatted(j) : NULL;
                    if (s && send_json(s)) { s_think_at = now_ms(); s_talk_ms = s_think_at; s_tts_done = false; set_state(FD_AI_THINKING); }
                    free(s);
                    cJSON_Delete(j);
                    free(c.text);
                }
                break;
            case CMD_TOOL:
                if (c.text) { run_tool_calls(c.text); free(c.text); }
                break;
            case CMD_STOP: stop = true; break;
            default: break;
            }
            continue;
        }
        if (!(xEventGroupGetBits(s_eg) & BIT_CONN)) {
            char q[16];
            if (quota_err(q, sizeof(q))) {   /* het quota: khong ket noi lai ngam, bao ro cho nguoi dung */
                if (!s_quit) fail(q);
                break;
            }
            if (reconnect_ws()) continue;
            if (!s_quit) fail(quota_err(q, sizeof(q)) ? q : fd_net_is_connected() ? "lost" : "wifi");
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
        } else if (st == FD_AI_THINKING && s_tts_done) {
            s_tts_done = false;
            set_state(FD_AI_IDLE);
            if (s_auto) listen_on();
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
    if (!s_q) s_q = xQueueCreate(16, sizeof(cmd_t));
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
    s_talk_ms = now_ms();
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
int64_t fd_assist_talk_ms(void) { portENTER_CRITICAL(&s_mux); int64_t v = s_talk_ms; portEXIT_CRITICAL(&s_mux); return v; }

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
