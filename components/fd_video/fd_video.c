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

enum { CMD_SEARCH = 1, CMD_PLAY, CMD_FAV_LIST, CMD_FAV_PLAY };
typedef struct {
    uint8_t type;
    int16_t idx;
    int32_t seg;   /* 5.8.7 CMD_FAV_PLAY: doan bat dau */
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
        /* 5.8.7: Video yeu thich dung ban _keep: 401 tu route moi (may chu cu chua co route, middleware phien) khong
         * duoc dang xuat may; Word Hunt giu hanh vi cu. */
        bool fav = !strncmp(path, "/api/devices/favorite-videos", 28);
        code = (fav ? fd_ota_api_get_mem_keep : fd_ota_api_get_mem_prog)(path, max, timeout_ms, out, len, cancelled,
                                                                       (void *)(uintptr_t)gen, &ra,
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

/* 5.8.7: log RAM khi cap phat that bai (noi bo / PSRAM: con trong + khoi lon nhat) de biet thieu loai nao. */
static void heap_log(const char *what)
{
    ESP_LOGW(TAG, "%s: het RAM? noi %u (lon nhat %u), PSRAM %u (lon nhat %u)", what,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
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

/* ---------- 5.8.7 Video yeu thich: phat tron video theo doan ----------
 * May chu (web-app /api/devices/favorite-videos/...) chia video thanh doan FDV1 ~6 s. Task fd_video (stack noi bo: TLS + token)
 * lo mang: manifest roi tai lan luot tung doan vao hang s_vq (toi da FAV_QUEUE doan = dang phat + 2 doan dem, moi doan <= 2 MB PSRAM).
 * Task fd_vplay (stack PSRAM, chi giai ma + dong ho) phat doan dau hang, xep san tieng doan ke vao fd_audio (noi lien mach) va
 * tha doan cu ngay khi tieng da sang doan moi. Tua = lenh phat moi tu doan dich (huy het, giai phong, tai lai). */
#define FAV_JSON_MAX      (16 * 1024)
#define FAV_QUEUE         3                   /* dang phat + 2 doan dem: mang cham / chap chon van phat lien */
#define FAV_START_SEGS    2                   /* doi du 2 doan moi bat dau phat (tru video 1 doan / loi tai / cho qua lau) */
#define FAV_START_WAIT_MS 8000
#define FAV_RETRY         3                   /* loi mang / may chu khi tai doan: thu lai (cho 1.5 s, 3 s) */
#define FAV_REND_STACK    6144
#define FAV_ID_LEN        12
#define FAV_CHANNEL_LEN   48

typedef struct {
    char id[FAV_ID_LEN];
    char title[FD_VIDEO_TITLE_LEN];
    char channel[FAV_CHANNEL_LEN];
} fav_t;

typedef struct {
    uint8_t *buf;
    fdv_t v;
    const int16_t *pcm;
    size_t nsamp;
    int seg;
} vseg_t;

static fav_t *s_favs;                  /* PSRAM FD_VFAV_MAX */
static int s_nfav, s_fav_cur = -1;
static bool s_fav_mode;                /* phien dang / vua phat la Video yeu thich (resume khi ENDED = phat lai tu dau) */
static char s_fav_id[FAV_ID_LEN];      /* video cua manifest dang giu */
static volatile uint32_t s_fav_dur_ms, s_fav_seg_ms, s_fav_pos_ms;
static volatile int s_fav_segs, s_fav_seg = -1;
static volatile bool s_fav_buffering;
static vseg_t s_vq[FAV_QUEUE];         /* s_mx: task mang chi them vao cuoi, task phat chi bo dau */
static int s_vq_n;
static volatile bool s_rend_alive, s_rend_stop;
static char s_fav_dl_err[24];          /* task mang het cach tai: task phat bao loi khi het doan da tai */

static bool fav_init(void)
{
    if (!s_favs) s_favs = heap_caps_calloc(FD_VFAV_MAX, sizeof(fav_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return s_favs != NULL;
}

static void do_fav_list(const cmd_t *c)
{
    uint8_t *body = NULL;
    int len = 0;
    int code = get_mem("/api/devices/favorite-videos", FAV_JSON_MAX, SEARCH_TIMEOUT_MS, c->gen, &body, &len, false);
    if (c->gen != s_gen) { free(body); return; }
    if (code != 200 || !body) {
        char e[24];
        http_err(code, e, sizeof(e));
        ESP_LOGW(TAG, "yeu thich: HTTP %d (%s)", code, e);
        free(body);
        set_state(c->gen, FD_VIDEO_ERROR, e);
        return;
    }
    cJSON *j = cJSON_ParseWithLength((const char *)body, (size_t)len);
    free(body);
    const cJSON *arr = j ? cJSON_GetObjectItemCaseSensitive(j, "videos") : NULL;
    fav_t *tmp = heap_caps_calloc(FD_VFAV_MAX, sizeof(fav_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int n = 0;
    const cJSON *it;
    if (tmp && cJSON_IsArray(arr)) {
        cJSON_ArrayForEach(it, arr) {
            if (n >= FD_VFAV_MAX) break;
            if (!cJSON_IsObject(it)) continue;
            jcpy(tmp[n].id, sizeof(tmp[n].id), it, "videoId");
            if (strlen(tmp[n].id) != FAV_ID_LEN - 1) continue;
            jcpy(tmp[n].title, sizeof(tmp[n].title), it, "title");
            jcpy(tmp[n].channel, sizeof(tmp[n].channel), it, "channel");
            if (!tmp[n].title[0]) strlcpy(tmp[n].title, tmp[n].id, sizeof(tmp[n].title));
            n++;
        }
    }
    bool parsed = j && cJSON_IsArray(arr);
    cJSON_Delete(j);
    LOCK();
    if (c->gen == s_gen) {
        if (tmp && parsed) memcpy(s_favs, tmp, sizeof(fav_t) * FD_VFAV_MAX);
        s_nfav = tmp && parsed ? n : 0;
        s_state = tmp && parsed ? FD_VIDEO_READY : FD_VIDEO_ERROR;
        strlcpy(s_err, !tmp ? "mem" : parsed ? "" : "server", sizeof(s_err));
    }
    UNLOCK();
    free(tmp);
    ESP_LOGI(TAG, "yeu thich: %d video", n);
}

static int jint(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : -1;
}

/* Lay manifest video id -> s_fav_*. false = loi (da dat trang thai). */
static bool fav_manifest(uint32_t gen, const char *id, int from)
{
    char path[112];
    snprintf(path, sizeof(path), "/api/devices/favorite-videos/manifest?v=%s&from=%d", id, from);
    uint8_t *body = NULL;
    int len = 0;
    int code = get_mem(path, JSON_MAX, SEARCH_TIMEOUT_MS, gen, &body, &len, false);
    if (gen != s_gen) { free(body); return false; }
    char e[24];
    if (code != 200 || !body) {
        http_err(code, e, sizeof(e));
        if (code == 422) strlcpy(e, "live", sizeof(e));
        else if (code == 404) strlcpy(e, "not_found", sizeof(e));
        ESP_LOGW(TAG, "manifest: HTTP %d (%s)", code, e);
        free(body);
        set_state(gen, FD_VIDEO_ERROR, e);
        return false;
    }
    cJSON *j = cJSON_ParseWithLength((const char *)body, (size_t)len);
    free(body);
    int dur = j ? jint(j, "durationMs") : -1, seg_ms = j ? jint(j, "segmentMs") : -1, segs = j ? jint(j, "segments") : -1;
    int fps = j ? jint(j, "fps") : -1;
    cJSON_Delete(j);
    if (dur <= 0 || seg_ms < 1000 || seg_ms > 10000 || segs <= 0 || segs > 0xFFFF || fps < 1 || fps > 30) {
        ESP_LOGW(TAG, "manifest hong");
        set_state(gen, FD_VIDEO_ERROR, "server");
        return false;
    }
    LOCK();
    if (gen == s_gen) {
        strlcpy(s_fav_id, id, sizeof(s_fav_id));
        s_fav_dur_ms = (uint32_t)dur;
        s_fav_seg_ms = (uint32_t)seg_ms;
        s_fav_segs = segs;
    }
    UNLOCK();
    ESP_LOGI(TAG, "manifest: %d ms, %d doan x %d ms", dur, segs, seg_ms);
    return true;
}

/* Tai doan seg vao *out (da kiem FDV1, PCM can 2 byte). Tra HTTP status (200 = ok), <0 loi mang / huy. */
/* 5.8.7 chan doan "Thieu bo nho": moi yeu cau doan gui kem RAM con trong (KB) -> hien trong log may chu:
 * hi / hl = RAM noi bo trong / khoi lon nhat, hp / hpl = PSRAM trong / khoi lon nhat, q = so doan dang giu.
 * Lan tai loi gan nhat (ma + RAM luc loi) gui kem yeu cau ke tiep: ec, fhi, fhl, fhp, fhpl. */
static char s_fav_fail[80];

static void heap_snap(char *out, size_t n, const char *pre)
{
    snprintf(out, n, "&%shi=%u&%shl=%u&%shp=%u&%shpl=%u", pre,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024), pre,
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024), pre,
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), pre,
             (unsigned)(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024));
}

static int fav_fetch(uint32_t gen, const char *id, int seg, vseg_t *out)
{
    char path[256];
    int code = -1;
    for (int a = 0; a < FAV_RETRY && gen == s_gen && !s_rend_stop; a++) {
        char hs[64];
        heap_snap(hs, sizeof(hs), "");
        snprintf(path, sizeof(path), "/api/devices/favorite-videos/segment?v=%s&i=%d%s&q=%d%s", id, seg, hs, s_vq_n, s_fav_fail);
        s_fav_fail[0] = 0;
        uint8_t *buf = NULL;
        int len = 0;
        int64_t t0 = esp_timer_get_time();
        code = get_mem(path, FDV_MAX, STREAM_TIMEOUT_MS, gen, &buf, &len, true);
        if (gen != s_gen) { free(buf); return -1; }
        if (code == 200 && buf) {
            fdv_t v;
            if (!fdv_parse(buf, len, &v)) {
                ESP_LOGW(TAG, "doan %d hong (%d B)", seg, len);
                free(buf);
                code = -4;
            } else {
                const int16_t *pcm = NULL;
                size_t nsamp = v.pcm_bytes / 2;
                if (nsamp) {
                    if (v.pcm_off & 1) {   /* bo dem co du 1 byte cuoi (ket thuc chuoi): day PCM len 1 byte cho can 2 */
                        memmove(buf + v.pcm_off + 1, buf + v.pcm_off, v.pcm_bytes);
                        pcm = (const int16_t *)(buf + v.pcm_off + 1);
                    } else {
                        pcm = (const int16_t *)(buf + v.pcm_off);
                    }
                }
                *out = (vseg_t){.buf = buf, .v = v, .pcm = pcm, .nsamp = nsamp, .seg = seg};
                ESP_LOGD(TAG, "doan %d/%d: %d B, %u khung, tai %d ms (noi %u / %u, PSRAM %u / %u)", seg + 1, s_fav_segs, len,
                         v.nframes, (int)((esp_timer_get_time() - t0) / 1000),
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                         (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                         (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
                return 200;
            }
        } else {
            free(buf);
            if (code == -3) heap_log("tai doan");
        }
        if (code != 200) {
            char fs[64];
            heap_snap(fs, sizeof(fs), "f");
            snprintf(s_fav_fail, sizeof(s_fav_fail), "&ec=%d%s", code, fs);
            ESP_LOGW(TAG, "doan %d: loi %d%s", seg, code, s_fav_fail);
        }
        /* loi khong thu lai: het han / sai video / sai doan / qua lon / het RAM */
        if (code == 401 || code == 403 || code == 404 || code == 410 || code == 416 || code == 422 || code == -2 || code == -3) break;
        ESP_LOGW(TAG, "doan %d: HTTP %d, thu lai", seg, code);
        for (int t = 0; t < 1500 * (a + 1) && gen == s_gen && !s_rend_stop; t += 100) vTaskDelay(pdMS_TO_TICKS(100));
    }
    return code;
}

/* 5.8.7 (sua "Thieu bo nho" khi tua): bo giai ma JPEG + stack / TCB task phat cap MOT lan cho ca phien Video yeu thich
 * va dung lai qua moi lan tua (truoc day moi lan tua: mo / dong bo giai ma + tao / xoa task -> cap phat lai giua luc
 * Wi-Fi / TCP dang giu nhieu RAM noi bo -> that bai = "mem"). Chi tha khi dung han (khong con lenh cho). */
static jpeg_dec_handle_t s_fav_dec;
static StackType_t *s_rend_stack;      /* PSRAM, FAV_REND_STACK byte */
/* TCB PHAI nam RAM noi bo (FreeRTOS assert khi TCB o PSRAM -> 5.8.7 build c757fc76fd khoi dong lai ngay khi phat):
 * bien tinh .bss, khong cap phat luc chay. Chi stack o PSRAM (giong xTaskCreatePinnedToCoreWithCaps). */
static StaticTask_t s_rend_tcb_buf;
static StaticTask_t *s_rend_tcb = &s_rend_tcb_buf;

static bool fav_res_get(void)
{
    for (int a = 0; a < 3; a++) {
        if (!s_rend_stack) s_rend_stack = heap_caps_malloc(FAV_REND_STACK, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_fav_dec) {
            jpeg_dec_config_t dc = DEFAULT_JPEG_DEC_CONFIG();
            dc.output_type = JPEG_PIXEL_FORMAT_RGB565_LE;
            if (jpeg_dec_open(&dc, &s_fav_dec) != JPEG_ERR_OK) s_fav_dec = NULL;
        }
        bool fb = fb_alloc();
        if (s_rend_stack && s_rend_tcb && s_fav_dec && fb) return true;
        heap_log(!fb ? "khung hinh" : !s_fav_dec ? "giai ma JPEG" : "task phat");
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return false;
}

static void fav_res_free(void)
{
    if (s_fav_dec) jpeg_dec_close(s_fav_dec);
    s_fav_dec = NULL;
    heap_caps_free(s_rend_stack);
    s_rend_stack = NULL;
}

/* Task phat (stack PSRAM): khong goi NVS / flash. Tu treo khi xong, task fd_video xoa (vTaskDelete, bo nho giu lai). */
static void fav_render(void *arg)
{
    const uint32_t gen = (uint32_t)(uintptr_t)arg;
    jpeg_dec_handle_t dec = s_fav_dec;   /* do task fd_video mo truoc khi tao task nay, khong dong o day */
    bool started = false, audio = false, queued = false, paused = false, hold = true;
    uint32_t base = 0;          /* mau tich luy luc bat dau doan dau hang */
    uint32_t segs_seen = 0;     /* so lan fd_audio da noi doan */
    uint32_t clk = 0;           /* dong ho du phong (mau) khi khong phat duoc tieng */
    int64_t last_us = 0;
    int last_fi = -1, bad = 0;
    const int64_t wait_from = esp_timer_get_time();
    while (gen == s_gen && !s_rend_stop) {
        vseg_t cur = {0}, nx = {0};
        LOCK();
        int n = s_vq_n;
        if (n > 0) cur = s_vq[0];
        if (n > 1) nx = s_vq[1];
        UNLOCK();
        int segs = s_fav_segs;
        if (!started) {
            if (n == 0) {
                if (s_fav_dl_err[0]) { set_state(gen, FD_VIDEO_ERROR, s_fav_dl_err); break; }
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            /* dem truoc FAV_START_SEGS doan de khong khung ngay sau khi bat dau */
            if (n < FAV_START_SEGS && cur.seg < segs - 1 && !s_fav_dl_err[0] &&
                esp_timer_get_time() - wait_from < (int64_t)FAV_START_WAIT_MS * 1000) {
                vTaskDelay(pdMS_TO_TICKS(20));
                continue;
            }
            audio = cur.pcm && fd_audio_clip_stream_start(cur.pcm, cur.nsamp) == ESP_OK;
            if (!audio) ESP_LOGW(TAG, "yeu thich: khong phat duoc tieng, hinh chay theo dong ho");
            started = true;
            paused = false;
            last_us = esp_timer_get_time();
            s_fav_seg = cur.seg;
            set_state(gen, FD_VIDEO_PLAYING, NULL);
        }
        /* xep san tieng doan ke de noi lien mach */
        if (n > 1 && !queued) queued = audio ? fd_audio_clip_queue(nx.pcm, nx.nsamp) : true;
        /* doan cuoi da nam trong fd_audio: tat giu phien de tieng ket thuc binh thuong (clip_done) */
        if (audio && hold && (cur.seg >= segs - 1 || (queued && nx.seg >= segs - 1))) {
            fd_audio_clip_hold(false);
            hold = false;
        }
        if (s_pause_req != paused) {
            paused = s_pause_req;
            if (audio) fd_audio_clip_pause(paused);
            set_state(gen, paused ? FD_VIDEO_PAUSED : FD_VIDEO_PLAYING, NULL);
        }
        int64_t now_us = esp_timer_get_time();
        uint32_t end = base + (uint32_t)cur.nsamp;
        uint32_t played;
        if (audio) {
            played = fd_audio_clip_played();
            if (!fd_audio_clip_active() && !fd_audio_clip_done()) {   /* tieng bi dung tu ben ngoai: chay tiep theo dong ho */
                ESP_LOGW(TAG, "yeu thich: phien tieng bi dong, chuyen sang dong ho");
                audio = false;
                clk = played;
            }
        } else {
            if (!paused) clk += (uint32_t)((now_us - last_us) * FDV_RATE / 1000000);
            if (clk > end && !(n > 1)) clk = end;   /* het doan da tai: dung dong ho cho doan ke */
            played = clk;
        }
        last_us = now_us;
        if (played >= end) {
            if (n > 1 && queued && (!audio || fd_audio_clip_segs() > segs_seen)) {   /* tieng da sang doan ke: tha doan cu */
                segs_seen++;
                base = end;
                queued = false;
                LOCK();
                uint8_t *old = s_vq[0].buf;
                int qn = s_vq_n;   /* task mang co the vua them doan: dich theo so hien tai */
                memmove(&s_vq[0], &s_vq[1], (size_t)(qn - 1) * sizeof(s_vq[0]));
                memset(&s_vq[qn - 1], 0, sizeof(s_vq[0]));
                s_vq_n = qn - 1;
                UNLOCK();
                free(old);
                s_fav_seg = nx.seg;
                s_fav_buffering = false;
                last_fi = -1;
                continue;
            }
            if (cur.seg >= segs - 1 && (!audio || fd_audio_clip_done() || !fd_audio_clip_active())) {   /* het video */
                LOCK();
                if (gen == s_gen) {
                    s_fav_pos_ms = s_fav_dur_ms;
                    s_fav_buffering = false;
                    s_pause_req = true;   /* bam Phat (fd_video_resume) = phat lai tu dau */
                    s_state = FD_VIDEO_ENDED;
                }
                UNLOCK();
                break;
            }
            played = end > 0 ? end - 1 : 0;
        }
        /* sap het doan dang phat ma chua tai xong doan ke (tieng dang giu im lang): bao dang tai / loi tai */
        bool starving = n < 2 && cur.seg < segs - 1 && played + FDV_RATE / 5 >= end;
        if (starving && s_fav_dl_err[0]) { set_state(gen, FD_VIDEO_ERROR, s_fav_dl_err); break; }
        if (gen == s_gen) s_fav_buffering = starving;
        uint32_t in_seg = played - base;
        s_fav_pos_ms = (uint32_t)cur.seg * s_fav_seg_ms + (uint32_t)((uint64_t)in_seg * 1000 / FDV_RATE);
        int fi = (int)((uint64_t)in_seg * cur.v.fps / FDV_RATE);
        if (fi >= cur.v.nframes) fi = cur.v.nframes - 1;
        if (fi != last_fi) {
            if (decode_frame(dec, &cur.v, fi, gen)) { last_fi = fi; bad = 0; }
            else if (gen == s_gen && ++bad > 8) { set_state(gen, FD_VIDEO_ERROR, "bad_clip"); break; }
            else last_fi = fi;
        }
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
    if (audio || fd_audio_clip_active()) fd_audio_clip_stop();   /* fd_audio khong con doc doan nao sau lenh nay */
    s_rend_alive = false;
    vTaskSuspend(NULL);
}

static void fav_free_queue(void)
{
    LOCK();
    int n = s_vq_n;
    vseg_t q[FAV_QUEUE];
    memcpy(q, s_vq, sizeof(q));
    memset(s_vq, 0, sizeof(s_vq));
    s_vq_n = 0;
    UNLOCK();
    for (int i = 0; i < n; i++) free(q[i].buf);
}

static void do_fav_play(const cmd_t *c)
{
    const uint32_t gen = c->gen;
    char id[FAV_ID_LEN];
    LOCK();
    bool have = gen == s_gen && c->idx >= 0 && c->idx < s_nfav;
    if (have) strlcpy(id, s_favs[c->idx].id, sizeof(id));
    bool reuse = have && s_fav_segs > 0 && !strcmp(s_fav_id, id);
    UNLOCK();
    if (!have) { set_state(gen, FD_VIDEO_ERROR, "no_clips"); return; }
    if (!reuse && !fav_manifest(gen, id, c->seg)) return;
    if (gen != s_gen) return;
    int segs = s_fav_segs;
    int next = c->seg < 0 ? 0 : c->seg >= segs ? segs - 1 : c->seg;
    s_fav_seg = next;
    s_fav_pos_ms = (uint32_t)next * s_fav_seg_ms;
    s_fav_buffering = false;
    s_fav_dl_err[0] = 0;
    if (!fav_res_get()) {
        set_state(gen, FD_VIDEO_ERROR, "mem");
        return;
    }
    s_rend_stop = false;
    s_rend_alive = true;
    TaskHandle_t rh = xTaskCreateStaticPinnedToCore(fav_render, "fd_vplay", FAV_REND_STACK, (void *)(uintptr_t)gen, 4,
                                                    s_rend_stack, s_rend_tcb, tskNO_AFFINITY);
    if (!rh) {
        s_rend_alive = false;
        heap_log("tao task phat");
        set_state(gen, FD_VIDEO_ERROR, "mem");
        return;
    }
    while (gen == s_gen && s_rend_alive) {
        LOCK();
        bool room = s_vq_n < FAV_QUEUE;
        UNLOCK();
        if (!room || next >= segs || s_fav_dl_err[0]) {
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }
        vseg_t sg = {0};
        int code = fav_fetch(gen, id, next, &sg);
        if (gen != s_gen || !s_rend_alive) {
            if (code == 200) free(sg.buf);
            break;
        }
        if (code == -3) {
            /* het RAM khi tai (thuong la PSRAM chua du khoi lien tuc): con doan dang giu -> cho task phat tha bot mot
             * doan roi tai lai, khong bao loi ngay. Chi bao "mem" khi hang da rong ma van khong cap duoc. */
            LOCK();
            int held = s_vq_n;
            UNLOCK();
            if (held > 0) {
                ESP_LOGW(TAG, "doan %d: thieu RAM, cho tha doan dang giu (%d) roi tai lai", next, held);
                for (;;) {
                    LOCK();
                    int now_n = s_vq_n;
                    UNLOCK();
                    if (now_n < held || gen != s_gen || !s_rend_alive) break;
                    vTaskDelay(pdMS_TO_TICKS(50));
                }
                continue;
            }
        }
        if (code != 200) {
            char e[24];
            if (code == -4) strlcpy(e, "bad_clip", sizeof(e));
            else http_err(code, e, sizeof(e));
            ESP_LOGW(TAG, "doan %d: bo cuoc (%s)", next, e);
            strlcpy(s_fav_dl_err, e, sizeof(s_fav_dl_err));   /* task phat bao loi khi het doan da tai */
            continue;
        }
        LOCK();
        s_vq[s_vq_n++] = sg;
        UNLOCK();
        next++;
    }
    /* dung (lenh moi / thoat / het video / loi): cho task phat dung tieng + thoat roi moi tha moi doan */
    s_rend_stop = true;
    for (int i = 0; i < 300 && s_rend_alive; i++) vTaskDelay(pdMS_TO_TICKS(10));
    if (s_rend_alive) ESP_LOGW(TAG, "fd_vplay thoat cham");
    while (s_rend_alive) vTaskDelay(pdMS_TO_TICKS(50));   /* khong tha bo dem khi task phat con doc */
    while (eTaskGetState(rh) != eSuspended) vTaskDelay(pdMS_TO_TICKS(2));   /* stack / TCB dung lai: phai xoa han */
    vTaskDelete(rh);
    fav_free_queue();
    /* tua / mo video khac (con lenh cho): giu bo giai ma + stack; dung han: tha */
    if (uxQueueMessagesWaiting(s_q) == 0) fav_res_free();
    ESP_LOGI(TAG, "yeu thich: giai phong bo dem (noi %u, PSRAM %u)", (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

static void worker(void *arg)
{
    (void)arg;
    cmd_t c;
    for (;;) {
        if (!xQueueReceive(s_q, &c, pdMS_TO_TICKS(IDLE_EXIT_MS))) {
            LOCK();
            if (uxQueueMessagesWaiting(s_q) == 0) {   /* nguoi gui giu s_mx khi gui + tao task: khong mat lenh */
                fav_res_free();   /* 5.8.7: khong con task phat nao (chi do_fav_play tao, da xoa truoc khi tra ve) */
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
        else if (c.type == CMD_FAV_LIST) do_fav_list(&c);
        else if (c.type == CMD_FAV_PLAY) do_fav_play(&c);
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
    s_fav_mode = false;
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
    s_fav_mode = false;
    s_state = FD_VIDEO_LOADING;
    s_err[0] = 0;
    s_cur = idx;
    s_has_frame = false;   /* an khung clip cu cho toi khi co khung moi */
    s_pause_req = false;
    send_locked(&c);
    UNLOCK();
}

/* ---------- 5.8.7 Video yeu thich: API ---------- */
void fd_vfav_list(void)
{
    if (!init_once() || !fav_init()) return;
    cmd_t c = {.type = CMD_FAV_LIST};
    LOCK();
    c.gen = ++s_gen;
    s_state = FD_VIDEO_SEARCHING;
    s_err[0] = 0;
    s_nfav = 0;
    s_fav_cur = -1;
    s_fav_mode = false;
    s_has_frame = false;
    s_pause_req = false;
    send_locked(&c);
    UNLOCK();
}

int fd_vfav_count(void)
{
    if (!s_mx) return 0;
    LOCK();
    int n = s_nfav;
    UNLOCK();
    return n;
}

static bool fav_field(int idx, int which, char *out, size_t cap)
{
    if (!out || !cap) return false;
    out[0] = 0;
    if (!s_mx || !s_favs) return false;
    LOCK();
    bool ok = idx >= 0 && idx < s_nfav;
    if (ok) strlcpy(out, which == 0 ? s_favs[idx].title : which == 1 ? s_favs[idx].channel : s_favs[idx].id, cap);
    UNLOCK();
    return ok;
}

bool fd_vfav_title(int idx, char *out, size_t cap) { return fav_field(idx, 0, out, cap); }
bool fd_vfav_channel(int idx, char *out, size_t cap) { return fav_field(idx, 1, out, cap); }

/* goi khi giu s_mx */
static void fav_play_locked(int idx, int seg)
{
    cmd_t c = {.type = CMD_FAV_PLAY, .idx = (int16_t)idx, .seg = seg, .gen = ++s_gen};
    s_state = FD_VIDEO_LOADING;
    s_err[0] = 0;
    s_fav_cur = idx;
    s_fav_mode = true;
    s_pause_req = false;
    s_replay = false;
    s_fav_buffering = false;
    send_locked(&c);
}

void fd_vfav_play(int idx, int seg)
{
    if (!init_once() || !fav_init()) return;
    LOCK();
    if (idx < 0 || idx >= s_nfav) {
        UNLOCK();
        return;
    }
    if (idx != s_fav_cur || strcmp(s_fav_id, s_favs[idx].id) != 0) {   /* video khac: an khung cu, lay manifest moi */
        s_has_frame = false;
        s_fav_id[0] = 0;
        s_fav_segs = 0;
        s_fav_dur_ms = 0;
        s_fav_seg = -1;
    }
    s_fav_pos_ms = s_fav_seg_ms * (uint32_t)(seg > 0 ? seg : 0);
    fav_play_locked(idx, seg);
    UNLOCK();
}

void fd_vfav_seek(int delta)
{
    if (!s_mx || !delta) return;
    LOCK();
    int segs = s_fav_segs, cur = s_fav_seg;
    if (s_fav_mode && s_fav_cur >= 0 && segs > 0 && cur >= 0) {
        int target = cur + delta;
        target = target < 0 ? 0 : target >= segs ? segs - 1 : target;
        s_fav_seg = target;
        s_fav_pos_ms = s_fav_seg_ms * (uint32_t)target;
        fav_play_locked(s_fav_cur, target);   /* giu khung dang hien cho toi khi co khung moi */
    }
    UNLOCK();
}

int fd_vfav_index(void) { return s_fav_mode ? s_fav_cur : -1; }
uint32_t fd_vfav_pos_ms(void) { return s_fav_pos_ms; }
uint32_t fd_vfav_dur_ms(void) { return s_fav_dur_ms; }
int fd_vfav_segment(void) { return s_fav_seg; }
int fd_vfav_segments(void) { return s_fav_segs; }
bool fd_vfav_buffering(void) { return s_fav_buffering; }

void fd_video_pause(void)
{
    int st = s_state;
    if (st == FD_VIDEO_PLAYING) s_pause_req = true;
}

void fd_video_resume(void)
{
    int st = s_state;
    if (st == FD_VIDEO_ENDED && s_fav_mode && s_mx) {   /* 5.8.7: Video yeu thich het -> phat lai tu doan dau */
        LOCK();
        if (s_state == FD_VIDEO_ENDED && s_fav_cur >= 0 && s_fav_cur < s_nfav) fav_play_locked(s_fav_cur, 0);
        UNLOCK();
        return;
    }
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
    s_nfav = 0;   /* 5.8.7 Video yeu thich (doan dang tai / phat da duoc task fd_video tha khi thoat) */
    s_fav_cur = -1;
    s_fav_mode = false;
    s_fav_id[0] = 0;
    s_fav_segs = 0;
    s_fav_dur_ms = 0;
    s_fav_pos_ms = 0;
    s_fav_seg = -1;
    s_fav_buffering = false;
    UNLOCK();
    xSemaphoreTake(s_fbmx, portMAX_DELAY);   /* cho khung dang giai ma (<= vai chuc ms) */
    for (int i = 0; i < 2; i++) {
        heap_caps_free(s_fb[i]);
        s_fb[i] = NULL;
    }
    xSemaphoreGive(s_fbmx);
}
