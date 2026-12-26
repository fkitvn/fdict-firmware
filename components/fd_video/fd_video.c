/* 5.7.8 Video ngu canh (Word Hunt). Xem include/fd_video.h. Log tag fd_video, khong log token / URL clip. */
#include "fd_video.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_jpeg_dec.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "fd_audio.h"
#include "fd_ota.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "fd_video";

#define FDV_HDR           28
#define FDV_MAX           (2 * 1024 * 1024)   /* = MAX_FDV_BYTES may chu */
#define FDV_RATE          16000
#define JSON_MAX          (32 * 1024)
#define SEARCH_TIMEOUT_MS 45000               /* may chu tim phu de YouTube (yt-dlp) */
#define STREAM_TIMEOUT_MS 45000               /* may chu cat clip (ffmpeg) */
#define NET_RETRY         3                   /* 429 / 503 busy: cho Retry-After roi thu lai */
#define TASK_STACK        8192                /* noi bo: TLS + doc NVS token khong duoc chay tren stack PSRAM */
#define IDLE_EXIT_MS      10000               /* task tu thoat khi ranh */
#define FB_BYTES          (FD_VIDEO_W * FD_VIDEO_H * 2)
#define TOKEN_LEN         520                 /* may chu: token <= 512 */
#define TICK_MS           5

typedef struct {
    char token[TOKEN_LEN];
    char text[FD_VIDEO_TEXT_LEN];
    char title[FD_VIDEO_TITLE_LEN];
} clip_t;

enum { CMD_SEARCH = 1, CMD_PLAY };
typedef struct {
    uint8_t type;
    int16_t idx;
    uint32_t gen;
    char word[64];
} cmd_t;

static SemaphoreHandle_t s_mx;     /* trang thai, danh sach clip, loi, bat tay khung */
static SemaphoreHandle_t s_fbmx;   /* vong doi bo dem khung: giai ma <-> fd_video_release */
static QueueHandle_t s_q;
static TaskHandle_t s_task;
static volatile uint32_t s_gen;    /* ++ moi lenh tim / phat / dung: huy viec dang lam */
static volatile int s_state;
static char s_err[24];
static clip_t *s_clips;            /* PSRAM FD_VIDEO_CLIPS */
static int s_nclips, s_cur = -1;
static volatile bool s_pause_req, s_replay, s_loop = true;
static volatile int s_dl_pct = -1;   /* 5.7.10: % da tai .fdv (0..100), -1 = khong biet Content-Length / chua tai */
/* bat tay khung (s_mx): task giai ma vao bo != s_shown; LVGL lay s_ready (khi khong dang ghi) lam s_shown */
static uint8_t *s_fb[2];
static int s_shown = -1, s_ready = -1, s_writing = -1;
static uint32_t s_seq, s_shown_seq;
static bool s_has_frame;

#define LOCK()   xSemaphoreTake(s_mx, portMAX_DELAY)
#define UNLOCK() xSemaphoreGive(s_mx)

static bool init_once(void)
{
    if (s_mx && s_fbmx && s_q && s_clips) return true;
    if (!s_mx) s_mx = xSemaphoreCreateMutex();
    if (!s_fbmx) s_fbmx = xSemaphoreCreateMutex();
    if (!s_q) s_q = xQueueCreate(4, sizeof(cmd_t));
    if (!s_clips) s_clips = heap_caps_calloc(FD_VIDEO_CLIPS, sizeof(clip_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_mx && s_fbmx && s_q && s_clips;
}

/* chi dat trang thai neu lenh van con hieu luc (s_mx) */
static void set_state(uint32_t gen, int st, const char *err)
{
    LOCK();
    if (gen == s_gen) {
        s_state = st;
        if (err) strlcpy(s_err, err, sizeof(s_err));
        else if (st != FD_VIDEO_ERROR) s_err[0] = 0;
    }
    UNLOCK();
}

static bool cancelled(void *ctx) { return (uint32_t)(uintptr_t)ctx != s_gen; }

static void url_enc(char *o, size_t n, const char *s)
{
    static const char *const HX = "0123456789ABCDEF";
    size_t k = 0;
    for (; s && *s && k + 4 < n; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
            c == '~') {
            o[k++] = (char)c;
        } else {
            o[k++] = '%';
            o[k++] = HX[c >> 4];
            o[k++] = HX[c & 15];
        }
    }
    o[k] = 0;
}

static void http_err(int code, char *out, size_t n)
{
    if (code == -1) strlcpy(out, "net", n);
    else if (code == -2) strlcpy(out, "too_large", n);
    else if (code == -3) strlcpy(out, "mem", n);
    else if (code == 401) strlcpy(out, "auth", n);
    else if (code == 429 || code == 503) strlcpy(out, "busy", n);
    else if (code == 410) strlcpy(out, "expired", n);
    else if (code == 502) strlcpy(out, "server", n);
    else snprintf(out, n, "http_%d", code);
}

/* GET co thu lai khi may chu ban (429 / 503 + Retry-After), dung ngay khi lenh bi thay */
/* 5.7.10: tien do tai .fdv -> s_dl_pct */
static void dl_prog(int got, int total, void *ctx)
{
    (void)ctx;
    if (total <= 0) { s_dl_pct = -1; return; }
    int p = (int)((int64_t)got * 100 / total);
    s_dl_pct = p < 0 ? 0 : p > 100 ? 100 : p;
}

static int get_mem(const char *path, int max, int timeout_ms, uint32_t gen, uint8_t **out, int *len, bool progress)
{
    int code = -1;
    for (int a = 0; a < NET_RETRY; a++) {
        int ra = 0;
        if (progress) s_dl_pct = 0;
        code = fd_ota_api_get_mem_prog(path, max, timeout_ms, out, len, cancelled, (void *)(uintptr_t)gen, &ra,
                                      progress ? dl_prog : NULL, NULL);
        if ((code != 429 && code != 503) || a + 1 >= NET_RETRY) break;
        int wait_ms = (ra < 1 ? 2 : ra > 10 ? 10 : ra) * 1000;
        for (int t = 0; t < wait_ms && gen == s_gen; t += 100) vTaskDelay(pdMS_TO_TICKS(100));
        if (gen != s_gen) return -1;
    }
    return code;
}

/* ---------- tim clip ---------- */
static void jcpy(char *out, size_t n, const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    strlcpy(out, cJSON_IsString(v) && v->valuestring ? v->valuestring : "", n);
}

static void do_search(const cmd_t *c)
{
    char enc[3 * sizeof(c->word) + 1];
    url_enc(enc, sizeof(enc), c->word);
    char path[256];
    snprintf(path, sizeof(path), "/api/devices/word-hunt/clips?word=%s&limit=%d", enc, FD_VIDEO_CLIPS);
    uint8_t *body = NULL;
    int len = 0;
    int code = get_mem(path, JSON_MAX, SEARCH_TIMEOUT_MS, c->gen, &body, &len, false);
    if (c->gen != s_gen) { free(body); return; }
    if (code != 200 || !body) {
        char e[24];
        http_err(code, e, sizeof(e));
        ESP_LOGW(TAG, "tim: HTTP %d (%s)", code, e);
        free(body);
        set_state(c->gen, FD_VIDEO_ERROR, e);
        return;
    }
    cJSON *j = cJSON_ParseWithLength((const char *)body, (size_t)len);
    free(body);
    const cJSON *arr = j ? cJSON_GetObjectItemCaseSensitive(j, "clips") : NULL;
    clip_t *tmp = heap_caps_calloc(FD_VIDEO_CLIPS, sizeof(clip_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int n = 0;
    const cJSON *it;
    if (tmp && cJSON_IsArray(arr)) {
        cJSON_ArrayForEach(it, arr) {
            if (n >= FD_VIDEO_CLIPS) break;
            if (!cJSON_IsObject(it)) continue;
            jcpy(tmp[n].token, sizeof(tmp[n].token), it, "token");
            if (!tmp[n].token[0] || strlen(tmp[n].token) >= TOKEN_LEN - 1) continue;
            jcpy(tmp[n].text, sizeof(tmp[n].text), it, "text");
            jcpy(tmp[n].title, sizeof(tmp[n].title), it, "title");
            n++;
        }
    }
    cJSON_Delete(j);
    LOCK();
    if (c->gen == s_gen) {
        if (tmp) memcpy(s_clips, tmp, sizeof(clip_t) * FD_VIDEO_CLIPS);
        s_nclips = tmp ? n : 0;
        s_cur = -1;
        s_state = n > 0 ? FD_VIDEO_READY : FD_VIDEO_ERROR;
        strlcpy(s_err, !tmp ? "mem" : n > 0 ? "" : "no_clips", sizeof(s_err));
    }
    UNLOCK();
    free(tmp);
    ESP_LOGI(TAG, "tim: %d clip", n);
}

/* ---------- phat clip ---------- */
static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }

typedef struct {
    uint8_t *buf;
    int len;
    uint8_t fps;
    uint16_t nframes;
    uint32_t pcm_off, pcm_bytes, dur_ms;
} fdv_t;

/* Kiem FDV1 day du (bang khung, moc JPEG, PCM) truoc khi giai ma / dua cho task am thanh */
static bool fdv_parse(uint8_t *b, int len, fdv_t *v)
{
    if (len < FDV_HDR || memcmp(b, "FDV1", 4) != 0) return false;
    if (rd16(b + 4) != FD_VIDEO_W || rd16(b + 6) != FD_VIDEO_H) return false;
    v->buf = b;
    v->len = len;
    v->fps = b[8];
    v->nframes = rd16(b + 10);
    v->pcm_off = rd32(b + 16);
    v->pcm_bytes = rd32(b + 20);
    v->dur_ms = rd32(b + 24);
    if (v->fps < 1 || v->fps > 30 || v->nframes == 0 || rd32(b + 12) != FDV_RATE) return false;
    uint32_t table_end = FDV_HDR + (uint32_t)v->nframes * 8;
    if (table_end > (uint32_t)len || v->pcm_off < table_end || v->pcm_off > (uint32_t)len ||
        v->pcm_bytes > (uint32_t)len - v->pcm_off)
        return false;
    for (uint32_t i = 0; i < v->nframes; i++) {
        uint32_t off = rd32(b + FDV_HDR + i * 8), sz = rd32(b + FDV_HDR + i * 8 + 4);
        if (sz < 4 || off < table_end || off > v->pcm_off || sz > v->pcm_off - off) return false;
        if (b[off] != 0xFF || b[off + 1] != 0xD8) return false;
    }
    return true;
}

static bool fb_alloc(void)
{
    bool ok = true;
    xSemaphoreTake(s_fbmx, portMAX_DELAY);
    for (int i = 0; i < 2; i++) {
        if (!s_fb[i]) s_fb[i] = heap_caps_aligned_alloc(16, FB_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_fb[i]) ok = false;
    }
    xSemaphoreGive(s_fbmx);
    return ok;
}

/* Giai ma khung fi vao bo dem khong hien thi, roi cong bo cho LVGL. false = loi JPEG. */
static bool decode_frame(jpeg_dec_handle_t dec, const fdv_t *v, int fi, uint32_t gen)
{
    LOCK();
    int target = s_shown == 0 ? 1 : 0;
    s_writing = target;
    UNLOCK();
    bool ok = false;
    xSemaphoreTake(s_fbmx, portMAX_DELAY);
    if (gen == s_gen && s_fb[target]) {
        const uint8_t *e = v->buf + FDV_HDR + fi * 8;
        jpeg_dec_io_t io = {.inbuf = v->buf + rd32(e), .inbuf_len = (int)rd32(e + 4), .outbuf = s_fb[target]};
        jpeg_dec_header_info_t hi;
        int need = 0;
        if (jpeg_dec_parse_header(dec, &io, &hi) == JPEG_ERR_OK && hi.width == FD_VIDEO_W && hi.height == FD_VIDEO_H &&
            jpeg_dec_get_outbuf_len(dec, &need) == JPEG_ERR_OK && need <= FB_BYTES)
            ok = jpeg_dec_process(dec, &io) == JPEG_ERR_OK;
    }
    xSemaphoreGive(s_fbmx);
    LOCK();
    s_writing = -1;
    if (ok && gen == s_gen) {
        s_ready = target;
        s_seq++;
        s_has_frame = true;
    }
    UNLOCK();
    return ok;
}

static void do_play(const cmd_t *c)
{
    const uint32_t gen = c->gen;
    char *path = malloc(TOKEN_LEN * 3 + 64);
    char *token = malloc(TOKEN_LEN);
    if (!path || !token) { free(path); free(token); set_state(gen, FD_VIDEO_ERROR, "mem"); return; }
    LOCK();
    bool have = gen == s_gen && c->idx >= 0 && c->idx < s_nclips;
    if (have) strlcpy(token, s_clips[c->idx].token, TOKEN_LEN);
    UNLOCK();
    if (!have) { free(path); free(token); set_state(gen, FD_VIDEO_ERROR, "no_clips"); return; }
    strcpy(path, "/api/devices/word-hunt/stream?token=");
    url_enc(path + strlen(path), TOKEN_LEN * 3, token);
    memset(token, 0, TOKEN_LEN);
    free(token);
    uint8_t *buf = NULL;
    int len = 0;
    int64_t t0 = esp_timer_get_time();
    s_dl_pct = 0;
    int code = get_mem(path, FDV_MAX, STREAM_TIMEOUT_MS, gen, &buf, &len, true);
    free(path);
    if (gen != s_gen) { free(buf); return; }   /* lenh moi / dung: giai phong ngay */
    if (code != 200 || !buf) {
        char e[24];
        http_err(code, e, sizeof(e));
        ESP_LOGW(TAG, "tai clip: HTTP %d (%s)", code, e);
        free(buf);
        set_state(gen, FD_VIDEO_ERROR, e);
        return;
    }
    fdv_t v;
    if (!fdv_parse(buf, len, &v)) {
        ESP_LOGW(TAG, "clip hong (%d B)", len);
        free(buf);
        set_state(gen, FD_VIDEO_ERROR, "bad_clip");
        return;
    }
    /* PCM s16 can canh 2 byte: bo dem co du 1 byte sau cung (ket thuc chuoi) -> day len 1 byte */
    const int16_t *pcm = NULL;
    size_t nsamp = v.pcm_bytes / 2;
    if (nsamp) {
        if (v.pcm_off & 1) {
            memmove(buf + v.pcm_off + 1, buf + v.pcm_off, v.pcm_bytes);
            pcm = (const int16_t *)(buf + v.pcm_off + 1);
        } else {
            pcm = (const int16_t *)(buf + v.pcm_off);
        }
    }
    uint32_t dur_ms = nsamp ? (uint32_t)(nsamp * 1000 / FDV_RATE) : v.dur_ms;
    if (!dur_ms) dur_ms = (uint32_t)v.nframes * 1000 / v.fps;
    ESP_LOGI(TAG, "clip: %d B, %u khung %u fps, %u ms, tai %d ms", len, v.nframes, v.fps, (unsigned)dur_ms,
             (int)((esp_timer_get_time() - t0) / 1000));
    jpeg_dec_config_t dc = DEFAULT_JPEG_DEC_CONFIG();
    dc.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;   /* = LV_COLOR_FORMAT_RGB565 (port LVGL tu dao byte khi day ra ILI9341) */
    jpeg_dec_handle_t dec = NULL;
    if (!fb_alloc() || jpeg_dec_open(&dc, &dec) != JPEG_ERR_OK) {
        if (dec) jpeg_dec_close(dec);
        free(buf);
        set_state(gen, FD_VIDEO_ERROR, "mem");
        return;
    }
    bool loop = s_loop, paused = false, ended = false;
    bool audio = pcm && fd_audio_clip_start(pcm, nsamp, loop) == ESP_OK;
    if (!audio) ESP_LOGW(TAG, "khong phat duoc tieng: hinh chay theo dong ho");
    int64_t clk0 = esp_timer_get_time(), clk_pause = 0;   /* dong ho du phong khi khong co tieng */
    int last = -1, bad = 0;
    s_replay = false;
    set_state(gen, FD_VIDEO_PLAYING, NULL);
    while (gen == s_gen) {
        if (s_loop != loop) {
            loop = s_loop;
            if (audio) fd_audio_clip_loop(loop);
        }
        if (ended && (s_replay || !s_pause_req)) {
            s_replay = false;
            if (!s_pause_req) {   /* Phat lai tu dau */
                ended = false;
                last = -1;
                if (audio) audio = fd_audio_clip_start(pcm, nsamp, loop) == ESP_OK;
                clk0 = esp_timer_get_time();
                clk_pause = 0;
                set_state(gen, FD_VIDEO_PLAYING, NULL);
            }
        }
        if (!ended && s_pause_req != paused) {
            paused = s_pause_req;
            if (audio) fd_audio_clip_pause(paused);
            if (paused) clk_pause = esp_timer_get_time();
            else if (clk_pause) { clk0 += esp_timer_get_time() - clk_pause; clk_pause = 0; }
            set_state(gen, paused ? FD_VIDEO_PAUSED : FD_VIDEO_PLAYING, NULL);
        }
        uint32_t ms;
        if (audio) {
            ms = (uint32_t)((uint64_t)fd_audio_clip_pos_samples() * 1000 / FDV_RATE);
            if (!ended && fd_audio_clip_done()) ended = true;
        } else {
            int64_t now = paused && clk_pause ? clk_pause : esp_timer_get_time();
            ms = (uint32_t)((now - clk0) / 1000);
            if (ms >= dur_ms) {
                if (loop) { clk0 += (int64_t)dur_ms * 1000; ms -= dur_ms; }
                else if (!ended) ended = true;
            }
        }
        if (ended) {
            if (s_state != FD_VIDEO_ENDED) {
                s_pause_req = true;   /* bam Phat (resume) = phat lai */
                set_state(gen, FD_VIDEO_ENDED, NULL);
            }
            ms = dur_ms;
        }
        int fi = (int)((uint64_t)ms * v.fps / 1000);
        if (fi >= v.nframes) fi = v.nframes - 1;
        if (fi != last) {
            if (decode_frame(dec, &v, fi, gen)) { last = fi; bad = 0; }
            else if (gen == s_gen && ++bad > 8) { set_state(gen, FD_VIDEO_ERROR, "bad_clip"); break; }
            else last = fi;   /* bo khung hong, sang khung sau */
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
    if (audio || fd_audio_clip_active()) fd_audio_clip_stop();   /* task am thanh nha PCM truoc khi giai phong */
    jpeg_dec_close(dec);
    free(buf);
    ESP_LOGI(TAG, "clip: giai phong bo dem");
}

static void worker(void *arg)
{
    (void)arg;
    cmd_t c;
    for (;;) {
        if (!xQueueReceive(s_q, &c, pdMS_TO_TICKS(IDLE_EXIT_MS))) {
            LOCK();
            if (uxQueueMessagesWaiting(s_q) == 0) {   /* nguoi gui giu s_mx khi gui + tao task: khong mat lenh */
                s_task = NULL;
                UNLOCK();
                vTaskDelete(NULL);
            }
            UNLOCK();
            continue;
        }
        if (c.gen != s_gen) continue;   /* da bi lenh moi thay */
        if (c.type == CMD_SEARCH) do_search(&c);
        else if (c.type == CMD_PLAY) do_play(&c);
    }
}

/* goi khi giu s_mx */
static void send_locked(const cmd_t *c)
{
    if (xQueueSend(s_q, c, 0) != pdTRUE) {   /* lenh cu deu da bi gen moi thay */
        xQueueReset(s_q);
        xQueueSend(s_q, c, 0);
    }
    if (!s_task && xTaskCreate(worker, "fd_video", TASK_STACK, NULL, 4, &s_task) != pdPASS) {
        s_task = NULL;
        s_gen++;
        s_state = FD_VIDEO_ERROR;
        strlcpy(s_err, "mem", sizeof(s_err));
        ESP_LOGE(TAG, "khong tao duoc task (RAM noi)");
    }
}

/* ---------- API ---------- */
void fd_video_search(const char *word)
{
    if (!init_once() || !word) return;
    while (*word == ' ') word++;
    cmd_t c = {.type = CMD_SEARCH};
    strlcpy(c.word, word, sizeof(c.word));
    LOCK();
    c.gen = ++s_gen;
    s_state = c.word[0] ? FD_VIDEO_SEARCHING : FD_VIDEO_ERROR;
    strlcpy(s_err, c.word[0] ? "" : "no_clips", sizeof(s_err));
    s_nclips = 0;
    s_cur = -1;
    s_has_frame = false;
    s_pause_req = false;
    if (c.word[0]) send_locked(&c);
    UNLOCK();
}

void fd_video_play(int idx)
{
    if (!init_once()) return;
    LOCK();
    if (idx < 0 || idx >= s_nclips) {
        UNLOCK();
        return;
    }
    cmd_t c = {.type = CMD_PLAY, .idx = (int16_t)idx, .gen = ++s_gen};
    s_state = FD_VIDEO_LOADING;
    s_err[0] = 0;
    s_cur = idx;
    s_has_frame = false;   /* an khung clip cu cho toi khi co khung moi */
    s_pause_req = false;
    send_locked(&c);
    UNLOCK();
}

void fd_video_pause(void)
{
    int st = s_state;
    if (st == FD_VIDEO_PLAYING) s_pause_req = true;
}

void fd_video_resume(void)
{
    int st = s_state;
    if (st == FD_VIDEO_ENDED) s_replay = true;
    if (st == FD_VIDEO_PAUSED || st == FD_VIDEO_ENDED || st == FD_VIDEO_PLAYING) s_pause_req = false;
}

void fd_video_set_loop(bool on) { s_loop = on; }

void fd_video_stop(void)
{
    if (!s_mx) return;
    LOCK();
    s_gen++;   /* task thoat vong tai / phat, dung tieng, giai phong .fdv */
    s_state = FD_VIDEO_IDLE;
    s_err[0] = 0;
    s_cur = -1;
    s_has_frame = false;
    s_pause_req = false;
    UNLOCK();
}

bool fd_video_is_active(void)
{
    int st = s_state;
    return st == FD_VIDEO_SEARCHING || st == FD_VIDEO_LOADING || st == FD_VIDEO_PLAYING || st == FD_VIDEO_PAUSED;
}

int fd_video_state(void) { return s_state; }

/* 5.7.10 fd.video_progress(): % da tai clip dang tai (0..100), -1 khi khong co Content-Length. */
int fd_video_progress(void) { return s_dl_pct; }

int fd_video_clip_count(void)
{
    if (!s_mx) return 0;
    LOCK();
    int n = s_nclips;
    UNLOCK();
    return n;
}

int fd_video_clip_index(void)
{
    if (!s_mx) return -1;
    LOCK();
    int i = s_cur;
    UNLOCK();
    return i;
}

static bool clip_field(int idx, bool title, char *out, size_t cap)
{
    if (!out || !cap) return false;
    out[0] = 0;
    if (!s_mx) return false;
    LOCK();
    bool ok = idx >= 0 && idx < s_nclips;
    if (ok) strlcpy(out, title ? s_clips[idx].title : s_clips[idx].text, cap);
    UNLOCK();
    return ok;
}

bool fd_video_clip_text(int idx, char *out, size_t cap) { return clip_field(idx, false, out, cap); }
bool fd_video_clip_title(int idx, char *out, size_t cap) { return clip_field(idx, true, out, cap); }

bool fd_video_err(char *out, size_t cap)
{
    if (!out || !cap) return false;
    out[0] = 0;
    if (!s_mx) return false;
    LOCK();
    strlcpy(out, s_err, cap);
    UNLOCK();
    return out[0] != 0;
}

const uint8_t *fd_video_frame_take(uint32_t *seq)
{
    if (!s_mx) return NULL;
    const uint8_t *p = NULL;
    LOCK();
    if (!s_has_frame) {
        s_shown = -1;
    } else if (s_ready >= 0 && s_ready != s_writing && s_ready != s_shown) {
        s_shown = s_ready;
        s_shown_seq = s_seq;
    }
    if (s_has_frame && s_shown >= 0) {
        p = s_fb[s_shown];
        if (seq) *seq = s_shown_seq;
    }
    UNLOCK();
    return p;
}

void fd_video_release(void)
{
    if (!s_mx) return;
    fd_video_stop();
    LOCK();
    s_nclips = 0;
    s_shown = s_ready = -1;
    s_loop = true;
    if (s_clips) memset(s_clips, 0, sizeof(clip_t) * FD_VIDEO_CLIPS);   /* xoa token clip khoi RAM */
    UNLOCK();
    xSemaphoreTake(s_fbmx, portMAX_DELAY);   /* cho khung dang giai ma (<= vai chuc ms) */
    for (int i = 0; i < 2; i++) {
        heap_caps_free(s_fb[i]);
        s_fb[i] = NULL;
    }
    xSemaphoreGive(s_fbmx);
}
