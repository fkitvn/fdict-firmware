/* 4.8.0 Tro choi: danh sach + tai + cai goi tro choi (xem fd_game.h). KHONG log token / header.
 * Moi viec mang chay trong task rieng (8 KB, tu xoa khi xong), UI chi doc trang thai.
 * 4.9.7: nhieu slot /data/games/<id>/ (feature.json = goi tai ve, meta.json = goi bo script), cache danh sach
 * /data/games/list.json; slot cu /data/game/ duoc chuyen sang khi dung lan dau. */
#include "fd_game.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "cJSON.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "fd_net.h"
#include "fd_ota.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "psa/crypto.h"

static const char *TAG = "fd_game";

#define GROOT      "/data/features"
#define LIST_CACHE "/data/games/list.json"
#define LEGACY_DIR "/data/game"            /* 4.8.0 - 4.9.6: mot slot */
#define DL_TMP     "/data/game.dl"
#define LIST_TMP   "/data/game_list.tmp"
#define LIST_MAX (16 * 1024)

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
static SemaphoreHandle_t s_mx;            /* bao ve s_list (memcpy lon, khong dung critical) */
static StaticSemaphore_t s_mx_buf;
static fd_game_status_t s_st;
static fd_game_entry_t *s_list;           /* PSRAM, FD_GAME_LIST_MAX */
static int s_n;
static bool s_cache_loaded;
static bool s_have_list;
static bool s_busy;
static fd_game_entry_t s_job;             /* muc dang cai (ban sao) */
static volatile uint32_t s_igen;          /* 5.0.1: tang khi Dat lai hoac xoa game dang tai -> task cai bo goi */
static volatile uint32_t s_gen;           /* 5.0.0: tang moi lan Dat lai; task tai/danh sach thay doi thi bo ket qua */

static void ensure_mx(void)
{
    if (s_mx) return;
    taskENTER_CRITICAL(&s_mux);
    if (!s_mx) s_mx = xSemaphoreCreateMutexStatic(&s_mx_buf);
    taskEXIT_CRITICAL(&s_mux);
}

static void *ps_calloc(size_t n)
{
    void *p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : calloc(1, n);
}

/* chep UTF-8 khong cat giua ky tu */
static void ucpy(char *out, size_t cap, const char *in)
{
    size_t n = in ? strlen(in) : 0;
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)in[n] & 0xC0) == 0x80) n--;
    }
    if (n) memcpy(out, in, n);
    out[n] = 0;
}

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) && v->valuestring ? v->valuestring : "";
}

static int jint(const cJSON *o, const char *k, int def)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsNumber(v) ? (int)v->valuedouble : def;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* "x.y.z" -> so so sanh duoc; -1 neu sai dinh dang */
static long ver_num(const char *s)
{
    unsigned a, b, c;
    if (!s || sscanf(s, "%u.%u.%u", &a, &b, &c) != 3 || a > 999 || b > 999 || c > 999) return -1;
    return (long)a * 1000000L + (long)b * 1000L + (long)c;
}

/* phien ban firmware dang chay: "FDict - 5.7.4" hoac "dev-FDict - 5.7.4" (ban cu: "FDict One - 4.8.0") -> x.y.z */
static long fw_num(void)
{
    const char *v = esp_app_get_description()->version;
    const char *p = strrchr(v, ' ');
    return ver_num(p ? p + 1 : v);
}

static bool fw_ok(const char *min_fw)
{
    if (!min_fw || !min_fw[0]) return true;
    long need = ver_num(min_fw), have = fw_num();
    return need >= 0 && have >= 0 && have >= need;
}

/* 4.9.2: ten icon: chi [a-z0-9_-], qua dai hoac ky tu la -> rong (firmware chon icon theo type) */
static void icon_cpy(char out[FD_GAME_ICON_LEN], const char *v)
{
    out[0] = 0;
    size_t n = strlen(v);
    if (n == 0 || n >= FD_GAME_ICON_LEN) return;
    for (size_t i = 0; i < n; i++) {
        char ch = v[i];
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-')) return;
    }
    memcpy(out, v, n + 1);
}

static bool safe_id(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n >= FD_GAME_ID_LEN) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return true;
}

/* chi duong dan tuong doi tren may chu FDict (token Bearer khong roi khoi may chu) */
static bool safe_path(const char *p)
{
    size_t n = strlen(p);
    if (n < 6 || n >= FD_GAME_PATH_LEN || strncmp(p, "/api/", 5) != 0 || strstr(p, "..")) return false;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)p[i];
        if (c <= ' ' || c >= 0x7F || c == '\\' || c == '#') return false;
    }
    return true;
}

static bool is_hex64(const char *s)
{
    if (strlen(s) != 64) return false;
    for (int i = 0; i < 64; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

static void set_state(fd_game_state_t st, const char *err, bool install)
{
    taskENTER_CRITICAL(&s_mux);
    s_st.state = st;
    s_st.install = install;
    if (err) strlcpy(s_st.err, err, sizeof(s_st.err));
    else s_st.err[0] = 0;
    if (st != FD_GAME_DOWNLOADING) s_busy = false;
    taskEXIT_CRITICAL(&s_mux);
}

static void http_err(char *out, size_t n, int code)
{
    if (code == 404) strlcpy(out, "none", n);
    else if (code == 401) strlcpy(out, "unpaired", n);
    else if (code == -2) strlcpy(out, "too_large", n);
    else if (code == -3) strlcpy(out, "fs", n);
    else if (code < 0) strlcpy(out, "net", n);
    else snprintf(out, n, "http_%d", code);
}

/* doc ca file vao PSRAM (+ NUL). NULL neu loi / qua lon. */
static char *read_all(const char *path, size_t max, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *buf = NULL;
    if (fseek(f, 0, SEEK_END) == 0) {
        long sz = ftell(f);
        if (sz > 0 && (size_t)sz <= max && fseek(f, 0, SEEK_SET) == 0) {
            buf = heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!buf) buf = malloc((size_t)sz + 1);
            if (buf && fread(buf, 1, (size_t)sz, f) == (size_t)sz) {
                buf[sz] = 0;
                if (len) *len = (size_t)sz;
            } else {
                free(buf);
                buf = NULL;
            }
        }
    }
    fclose(f);
    return buf;
}

static bool sha256_file(const char *path, char out[65])
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    psa_crypto_init();
    uint8_t *buf = malloc(2048);
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    bool ok = buf && psa_hash_setup(&op, PSA_ALG_SHA_256) == PSA_SUCCESS;
    size_t r;
    while (ok && (r = fread(buf, 1, 2048, f)) > 0) {
        if (psa_hash_update(&op, buf, r) != PSA_SUCCESS) ok = false;
    }
    if (ok && ferror(f)) ok = false;
    uint8_t h[32];
    size_t hl = 0;
    if (ok && (psa_hash_finish(&op, h, sizeof(h), &hl) != PSA_SUCCESS || hl != 32)) ok = false;
    if (!ok) psa_hash_abort(&op);
    free(buf);
    fclose(f);
    if (ok) for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", h[i]);
    return ok;
}

/* ---------- goi ---------- */
void fd_game_cfg_default(fd_game_cfg_t *c)
{
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->fall_ms = 4500;
    c->min_ms = 1300;
    c->every = 5;
    c->ramp_pct = 90;
    c->lives = 3;
}

/* Kiem JSON goi (hoac meta = goi bo script), dien cfg. type berry hoac assistant (5.7.2). */
/* 5.7.4: doc i18n.<vi|en|fr>.name cua goi / muc danh sach. */
static void parse_i18n_names(const cJSON *it, char out[3][FD_GAME_NAME_LEN])
{
    static const char *const L[3] = {"vi", "en", "fr"};
    for (int i = 0; i < 3; i++) out[i][0] = 0;
    const cJSON *i18n = cJSON_GetObjectItemCaseSensitive(it, "i18n");
    if (!cJSON_IsObject(i18n)) return;
    for (int i = 0; i < 3; i++) {
        const cJSON *o = cJSON_GetObjectItemCaseSensitive(i18n, L[i]);
        if (cJSON_IsObject(o)) ucpy(out[i], FD_GAME_NAME_LEN, jstr(o, "name"));
    }
}

static bool parse_pkg(const cJSON *j, fd_game_cfg_t *c, bool need_script)
{
    fd_game_cfg_default(c);
    if (!cJSON_IsObject(j) || jint(j, "format", 0) != 1) return false;
    const char *type = jstr(j, "type");
    if (strcmp(type, "berry") != 0 && strcmp(type, "assistant") != 0) return false;
    if (need_script) {
        size_t sl = strlen(jstr(j, "script"));
        if (sl == 0 || sl > FD_GAME_SCRIPT_MAX) return false;
    }
    const char *id = jstr(j, "id");
    if (!safe_id(id)) return false;
    ucpy(c->id, sizeof(c->id), id);
    ucpy(c->name, sizeof(c->name), jstr(j, "name")[0] ? jstr(j, "name") : id);
    parse_i18n_names(j, c->name_l);
    ucpy(c->version, sizeof(c->version), jstr(j, "version"));
    ucpy(c->min_fw, sizeof(c->min_fw), jstr(j, "min_fw"));
    c->runnable = fw_ok(c->min_fw);
    icon_cpy(c->icon, jstr(j, "icon"));
    ucpy(c->how, sizeof(c->how), jstr(j, "how"));
    c->plain = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "plain"));
    c->direct = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "direct")) || !strcmp(type, "assistant");
    c->words = c->direct && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j, "words"));
    const cJSON *cf = cJSON_GetObjectItemCaseSensitive(j, "config");
    if (cJSON_IsObject(cf)) {
        c->fall_ms = clampi(jint(cf, "fall_ms", c->fall_ms), 800, 15000);
        c->min_ms = clampi(jint(cf, "min_ms", c->min_ms), 500, c->fall_ms);
        c->every = clampi(jint(cf, "every", c->every), 1, 50);
        c->ramp_pct = clampi(jint(cf, "ramp_pct", c->ramp_pct), 50, 99);
        c->lives = clampi(jint(cf, "lives", c->lives), 1, 9);
    }
    return true;
}

static void slot_file(char *out, size_t n, const char *id, const char *file)
{
    snprintf(out, n, GROOT "/%s/%s", id, file);
}

static cJSON *load_json(const char *path, size_t max)
{
    size_t len = 0;
    char *buf = read_all(path, max, &len);
    if (!buf) return NULL;
    cJSON *j = cJSON_ParseWithLength(buf, len);
    free(buf);
    return j;
}

/* ghi file qua .tmp + rename (khong de file do dang khi mat dien) */
static bool write_atomic_len(const char *tmp, const char *path, const char *buf, size_t n)
{
    FILE *f = fopen(tmp, "wb");
    if (!f) return false;
    bool ok = n == 0 || fwrite(buf, 1, n, f) == n;
    ok = (fflush(f) == 0) && ok;
    ok = (fsync(fileno(f)) == 0) && ok;
    ok = (fclose(f) == 0) && ok;
    if (ok) ok = rename(tmp, path) == 0;
    if (!ok) unlink(tmp);
    return ok;
}

static bool write_file(const char *path, const char *txt)
{
    char tmp[96];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    return write_atomic_len(tmp, path, txt, strlen(txt));
}

/* meta.json = goi bo "script" (doc nhanh khi liet ke) */
static bool write_meta(cJSON *pkg, const char *id)
{
    char path[80];
    slot_file(path, sizeof(path), id, "meta.json");
    cJSON *m = cJSON_Duplicate(pkg, true);
    if (!m) return false;
    cJSON_DeleteItemFromObjectCaseSensitive(m, "script");
    char *txt = cJSON_PrintUnformatted(m);
    cJSON_Delete(m);
    bool ok = txt && write_file(path, txt);
    cJSON_free(txt);
    return ok;
}

/* Dua file goi da kiem (src) vao slot cua id: feature.json cu -> game.old, src -> feature.json, ghi meta. */
static bool slot_put(const char *src, cJSON *pkg, const char *id)
{
    char dir[64], cur[80], old[80];
    snprintf(dir, sizeof(dir), GROOT "/%s", id);
    if ((mkdir(GROOT, 0775) != 0 && errno != EEXIST) || (mkdir(dir, 0775) != 0 && errno != EEXIST)) return false;
    slot_file(cur, sizeof(cur), id, "feature.json");
    slot_file(old, sizeof(old), id, "game.old");
    struct stat sb;
    unlink(old);
    bool had = stat(cur, &sb) == 0;
    if (had && rename(cur, old) != 0) return false;
    if (rename(src, cur) != 0) {
        if (had) rename(old, cur);
        return false;
    }
    unlink(old);
    char bad[80];
    slot_file(bad, sizeof(bad), id, "bad");
    unlink(bad);
    return write_meta(pkg, id);
}

/* 5.0.0: xoa dir va moi thu ben trong (de quy toi da 3 cap). Gom ten truoc roi moi xoa: xoa trong luc readdir
 * tren LittleFS co the bo sot muc. Tra true neu dir khong con. */
static bool rm_tree(const char *dir, int depth)
{
    enum { NMAX = 32 };
    char (*names)[64] = NULL;
    for (int pass = 0; pass < 8; pass++) {   /* thu muc > NMAX muc: lap lai den khi rong */
        DIR *d = opendir(dir);
        if (!d) break;
        if (!names) names = ps_calloc(sizeof(*names) * NMAX);
        if (!names) { closedir(d); break; }
        int n = 0;
        struct dirent *e;
        while (n < NMAX && (e = readdir(d)) != NULL) {
            if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
            if (strlen(e->d_name) >= sizeof(names[0])) continue;
            strlcpy(names[n++], e->d_name, sizeof(names[0]));
        }
        closedir(d);
        if (n == 0) break;
        for (int i = 0; i < n; i++) {
            char p[160];
            snprintf(p, sizeof(p), "%.80s/%.63s", dir, names[i]);
            struct stat sb;
            if (stat(p, &sb) == 0 && S_ISDIR(sb.st_mode)) {
                if (depth > 0) rm_tree(p, depth - 1);
            } else if (unlink(p) != 0) {
                ESP_LOGW(TAG, "khong xoa duoc %s (errno %d)", p, errno);
            }
        }
    }
    free(names);
    rmdir(dir);
    struct stat sb;
    return stat(dir, &sb) != 0;
}
static void rm_tree1(const char *dir) { rm_tree(dir, 2); }

/* 4.9.7: chuyen slot cu /data/game/feature.json (neu la goi Berry hop le) sang /data/games/<id>/, xoa slot cu. */
static bool s_inited;
static void ensure_init(void)
{
    ensure_mx();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!s_inited) {
        s_inited = true;
        mkdir(GROOT, 0775);
        cJSON *j = load_json(LEGACY_DIR "/game.json", FD_GAME_PKG_MAX);
        fd_game_cfg_t c;
        if (j && parse_pkg(j, &c, true)) {
            bool ok = slot_put(LEGACY_DIR "/game.json", j, c.id);
            ESP_LOGI(TAG, "chuyen slot cu %s %s: %s", c.id, c.version, ok ? "ok" : "loi");
        }
        cJSON_Delete(j);
        rm_tree1(LEGACY_DIR);
    }
    xSemaphoreGive(s_mx);
}

bool fd_game_load(const char *id, fd_game_cfg_t *out)
{
    fd_game_cfg_t c;
    fd_game_cfg_default(&c);
    bool ok = false;
    if (id && safe_id(id)) {
        ensure_init();
        char path[80];
        slot_file(path, sizeof(path), id, "meta.json");
        cJSON *j = load_json(path, 16 * 1024);
        ok = j && parse_pkg(j, &c, false) && !strcmp(c.id, id);
        cJSON_Delete(j);
        if (!ok) {   /* meta hong / thieu: doc goi day du */
            slot_file(path, sizeof(path), id, "feature.json");
            j = load_json(path, FD_GAME_PKG_MAX);
            ok = j && parse_pkg(j, &c, true) && !strcmp(c.id, id);
            if (ok) write_meta(j, id);
            cJSON_Delete(j);
        }
    }
    if (ok) c.broken = fd_game_is_broken(c.id, c.version);
    if (out) *out = c;
    return ok;
}

static int cfg_name_cmp(const void *a, const void *b)
{
    return strcmp(((const fd_game_cfg_t *)a)->name, ((const fd_game_cfg_t *)b)->name);
}

int fd_game_installed_list(fd_game_cfg_t *out, int cap)
{
    if (!out || cap <= 0) return 0;
    ensure_init();
    int n = 0;
    DIR *d = opendir(GROOT);
    if (!d) return 0;
    struct dirent *e;
    while (n < cap && (e = readdir(d)) != NULL) {
        if (!safe_id(e->d_name)) continue;   /* bo ".", "..", list.json */
        if (fd_game_load(e->d_name, &out[n])) n++;
    }
    closedir(d);
    qsort(out, (size_t)n, sizeof(out[0]), cfg_name_cmp);
    return n;
}

char *fd_game_script(const char *id, size_t *len)
{
    if (len) *len = 0;
    if (!id || !safe_id(id)) return NULL;
    ensure_init();
    char path[80];
    slot_file(path, sizeof(path), id, "feature.json");
    cJSON *j = load_json(path, FD_GAME_PKG_MAX);
    fd_game_cfg_t c;
    char *out = NULL;
    if (j && parse_pkg(j, &c, true) && !strcmp(c.id, id)) {
        const char *sc = jstr(j, "script");
        size_t n = strlen(sc);
        out = ps_calloc(n + 1);
        if (out) {
            memcpy(out, sc, n);
            if (len) *len = n;
        }
    }
    cJSON_Delete(j);
    return out;
}

/* 4.9.9: xoa slot mot game (goi hong / khong doc duoc script) de cham lai la tai lai */
/* 4.9.9 xoa slot hong; 5.0.1 nut Xoa tro choi. Xoa an toan ca khi dang lam moi danh sach / dang tai:
 * dang tai chinh game nay thi task cai bo goi (s_igen). Tra true neu slot khong con. */
bool fd_game_remove(const char *id)
{
    if (!id || !safe_id(id)) return false;
    ensure_init();
    char dir[64];
    snprintf(dir, sizeof(dir), GROOT "/%s", id);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    taskENTER_CRITICAL(&s_mux);
    if (s_busy && s_st.install && !strcmp(s_job.id, id)) s_igen++;
    taskEXIT_CRITICAL(&s_mux);
    bool ok = rm_tree(dir, 2);
    xSemaphoreGive(s_mx);
    ESP_LOGI(TAG, "xoa tro choi %s: %s", id, ok ? "ok" : "loi");
    return ok;
}

bool fd_game_reset(void)
{
    ensure_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    s_gen++;   /* task tai / danh sach dang chay se bo ket qua */
    s_igen++;
    char ids[FD_GAME_INST_MAX][FD_GAME_ID_LEN];
    int n = 0;
    DIR *d = opendir(GROOT);
    if (d) {
        struct dirent *e;
        while (n < FD_GAME_INST_MAX && (e = readdir(d)) != NULL) {
            if (!safe_id(e->d_name)) continue;
            char path[80];
            snprintf(path, sizeof(path), GROOT "/%.31s/meta.json", e->d_name);
            cJSON *j = load_json(path, 16 * 1024);
            fd_game_cfg_t c;
            if (j && parse_pkg(j, &c, false)) strlcpy(ids[n++], e->d_name, FD_GAME_ID_LEN);
            cJSON_Delete(j);
        }
        closedir(d);
    }
    bool ok = rm_tree(LEGACY_DIR, 2);
    for (int i = 0; i < n; i++) {
        char dir[80];
        snprintf(dir, sizeof(dir), GROOT "/%.31s", ids[i]);
        if (!rm_tree(dir, 2)) ok = false;
    }
    unlink(DL_TMP);
    unlink(LIST_TMP);
    if (s_list) memset(s_list, 0, sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
    s_n = 0;
    s_have_list = false;
    s_cache_loaded = true;
    int left = 0;
    struct stat sb;
    if (stat(LEGACY_DIR, &sb) == 0) left++;
    xSemaphoreGive(s_mx);
    taskENTER_CRITICAL(&s_mux);
    s_st.n = 0;
    s_st.list_seq++;
    if (!s_busy) { s_st.state = FD_GAME_IDLE; s_st.err[0] = 0; }
    taskEXIT_CRITICAL(&s_mux);
    ESP_LOGI(TAG, "reset: xoa moi tro choi + cache: %s (con %d muc)", ok && left == 0 ? "ok" : "loi", left);
    return ok && left == 0;
}

/* ---------- danh sach ---------- */
/* JSON danh sach may chu -> muc hop le. Tra so muc, -1 neu sai dinh dang. */
static int parse_list(const char *buf, size_t len, fd_game_entry_t *tmp, int cap)
{
    cJSON *j = buf ? cJSON_ParseWithLength(buf, len) : NULL;
    const cJSON *g = j ? cJSON_GetObjectItemCaseSensitive(j, "games") : NULL;
    int n = -1;
    if (cJSON_IsArray(g)) {
        n = 0;
        const cJSON *it;
        cJSON_ArrayForEach(it, g) {
            const char *id = jstr(it, "id"), *pth = jstr(it, "path"), *sha = jstr(it, "sha256");
            if (!safe_id(id) || !safe_path(pth) || !is_hex64(sha)) continue;
            fd_game_entry_t cand;
            memset(&cand, 0, sizeof(cand));
            ucpy(cand.id, sizeof(cand.id), id);
            ucpy(cand.name, sizeof(cand.name), jstr(it, "name")[0] ? jstr(it, "name") : id);
            ucpy(cand.version, sizeof(cand.version), jstr(it, "version"));
            ucpy(cand.min_fw, sizeof(cand.min_fw), jstr(it, "min_fw"));
            ucpy(cand.path, sizeof(cand.path), pth);
            icon_cpy(cand.icon, jstr(it, "icon"));
            cand.berry = !strcmp(jstr(it, "type"), "berry");
            for (int k = 0; k < 64; k++) cand.sha256[k] = (char)((sha[k] >= 'A' && sha[k] <= 'F') ? sha[k] + 32 : sha[k]);
            cand.sha256[64] = 0;
            cand.size = clampi(jint(it, "size", 0), 0, FD_GAME_PKG_MAX + 1);
            cand.supported = cand.berry && fw_ok(cand.min_fw) && cand.size <= FD_GAME_PKG_MAX;
            int dup = -1;
            for (int k = 0; k < n; k++) if (!strcmp(tmp[k].id, cand.id)) { dup = k; break; }
            if (dup >= 0) {
                bool take = (cand.supported && !tmp[dup].supported) ||
                            (cand.supported == tmp[dup].supported && ver_num(cand.version) > ver_num(tmp[dup].version));
                if (take) tmp[dup] = cand;
            } else if (n < cap) {
                tmp[n++] = cand;
            }
        }
    }
    cJSON_Delete(j);
    return n;
}

static bool entry_eq(const fd_game_entry_t *a, const fd_game_entry_t *b)
{
    return !strcmp(a->id, b->id) && !strcmp(a->name, b->name) && !strcmp(a->version, b->version) &&
           !strcmp(a->min_fw, b->min_fw) && !strcmp(a->sha256, b->sha256) && !strcmp(a->path, b->path) &&
           !strcmp(a->icon, b->icon) && a->size == b->size && a->supported == b->supported && a->berry == b->berry;
}

void fd_game_load_cache(void)
{
    ensure_init();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    if (!s_cache_loaded) {
        s_cache_loaded = true;
        unlink(LIST_TMP);
        size_t len = 0;
        char *buf = read_all(LIST_CACHE, LIST_MAX, &len);
        if (buf) {
            fd_game_entry_t *tmp = ps_calloc(sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
            int n = tmp ? parse_list(buf, len, tmp, FD_GAME_LIST_MAX) : -1;
            free(buf);
            if (n >= 0) {
                if (!s_list) s_list = ps_calloc(sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
                if (s_list) {
                    memset(s_list, 0, sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
                    if (n > 0) memcpy(s_list, tmp, sizeof(fd_game_entry_t) * (size_t)n);
                    s_n = n;
                    s_have_list = true;
                    taskENTER_CRITICAL(&s_mux);
                    s_st.n = n;
                    taskEXIT_CRITICAL(&s_mux);
                }
            }
            free(tmp);
        }
    }
    xSemaphoreGive(s_mx);
}

bool fd_game_has_list(void)
{
    ensure_mx();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    bool have = s_have_list;
    xSemaphoreGive(s_mx);
    return have;
}

bool fd_game_apply_sync(const char *buf, size_t len)
{
    if (!buf || len == 0 || len > LIST_MAX) return false;
    ensure_init();
    uint32_t gen = s_gen;
    fd_game_entry_t *tmp = ps_calloc(sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
    if (!tmp) return false;
    int n = parse_list(buf, len, tmp, FD_GAME_LIST_MAX);
    if (n < 0) { free(tmp); return false; }
    xSemaphoreTake(s_mx, portMAX_DELAY);
    unlink(LIST_TMP);
    if (gen != s_gen) {
        xSemaphoreGive(s_mx);
        free(tmp);
        return false;
    }
    if (!s_list) s_list = ps_calloc(sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
    bool same = s_have_list && n == s_n;
    for (int i = 0; same && i < n && s_list; i++) same = entry_eq(&s_list[i], &tmp[i]);
    bool ok = true;
    if (!same) {
        mkdir(GROOT, 0775);
        ok = s_list && write_atomic_len(LIST_TMP, LIST_CACHE, buf, len);
        if (ok) {
            memset(s_list, 0, sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
            if (n > 0) memcpy(s_list, tmp, sizeof(fd_game_entry_t) * (size_t)n);
            s_n = n;
            s_have_list = true;
            s_cache_loaded = true;
        }
    }
    xSemaphoreGive(s_mx);
    free(tmp);
    if (ok && !same) {
        taskENTER_CRITICAL(&s_mux);
        s_st.n = n;
        s_st.list_seq++;
        taskEXIT_CRITICAL(&s_mux);
    }
    return ok;
}

void fd_game_mark_broken(const char *id)
{
    if (!id || !safe_id(id)) return;
    fd_game_cfg_t c;
    char ver[FD_GAME_VER_LEN] = "*";
    if (fd_game_load(id, &c) && c.version[0]) strlcpy(ver, c.version, sizeof(ver));
    ensure_init();
    char dir[64], bad[80], tmp[88];
    snprintf(dir, sizeof(dir), GROOT "/%s", id);
    slot_file(bad, sizeof(bad), id, "bad");
    snprintf(tmp, sizeof(tmp), "%s.tmp", bad);
    xSemaphoreTake(s_mx, portMAX_DELAY);
    mkdir(GROOT, 0775);
    mkdir(dir, 0775);
    write_atomic_len(tmp, bad, ver, strlen(ver));
    xSemaphoreGive(s_mx);
}

bool fd_game_is_broken(const char *id, const char *installed_ver)
{
    if (!id || !safe_id(id)) return false;
    char bad[80];
    slot_file(bad, sizeof(bad), id, "bad");
    size_t len = 0;
    char *buf = read_all(bad, FD_GAME_VER_LEN - 1, &len);
    if (!buf) return false;
    bool b = buf[0] != 0 && (!strcmp(buf, "*") || !installed_ver || !installed_ver[0] || !strcmp(buf, installed_ver));
    free(buf);
    return b;
}

int fd_game_list_cached(fd_game_entry_t *out, int cap)
{
    if (!out || cap <= 0) return 0;
    fd_game_load_cache();
    xSemaphoreTake(s_mx, portMAX_DELAY);
    int n = s_n < cap ? s_n : cap;
    if (n > 0 && s_list) memcpy(out, s_list, sizeof(fd_game_entry_t) * (size_t)n);
    else n = 0;
    xSemaphoreGive(s_mx);
    return n;
}

static bool begin(fd_game_state_t st, bool install)
{
    taskENTER_CRITICAL(&s_mux);
    if (s_busy) { taskEXIT_CRITICAL(&s_mux); return false; }
    s_busy = true;
    s_st.state = st;
    s_st.install = install;
    s_st.pct = 0;
    s_st.err[0] = 0;
    taskEXIT_CRITICAL(&s_mux);
    return true;
}

void fd_game_get(fd_game_status_t *out)
{
    if (!out) return;
    taskENTER_CRITICAL(&s_mux);
    *out = s_st;
    taskEXIT_CRITICAL(&s_mux);
}

/* ---------- cai ---------- */
static void prog_cb(int got, int total, void *ctx)
{
    (void)ctx;
    int pct = total > 0 ? (int)((int64_t)got * 100 / total) : 0;
    taskENTER_CRITICAL(&s_mux);
    s_st.pct = clampi(pct, 0, 100);
    taskEXIT_CRITICAL(&s_mux);
}

static void install_task(void *arg)
{
    (void)arg;
    const fd_game_entry_t *e = &s_job;
    char err[24] = "", sha[65] = "";
    cJSON *j = NULL;
    uint32_t gen = s_gen, igen = s_igen;
    unlink(DL_TMP);
    int code = fd_ota_api_get_file_q(e->path, DL_TMP, FD_GAME_PKG_MAX, prog_cb, NULL);
    ESP_LOGI(TAG, "install %s %s: HTTP %d", e->id, e->version, code);
    struct stat sb;
    if (code != 200) {
        http_err(err, sizeof(err), code);
    } else if (stat(DL_TMP, &sb) != 0 || sb.st_size <= 0 || (e->size > 0 && sb.st_size != e->size)) {
        strlcpy(err, "format", sizeof(err));
    } else if (!sha256_file(DL_TMP, sha) || strcmp(sha, e->sha256) != 0) {
        strlcpy(err, "sha256", sizeof(err));
    } else {
        size_t len = 0;
        char *buf = read_all(DL_TMP, FD_GAME_PKG_MAX, &len);
        bool got = buf != NULL;
        j = got ? cJSON_ParseWithLength(buf, len) : NULL;
        free(buf);
        fd_game_cfg_t c;
        if (!j) strlcpy(err, got ? "format" : "nomem", sizeof(err));
        else if (!fw_ok(jstr(j, "min_fw"))) strlcpy(err, "min_fw", sizeof(err));
        else if (!parse_pkg(j, &c, true) || strcmp(c.id, e->id) != 0) strlcpy(err, "format", sizeof(err));
    }
    /* 4.9.7: chi thay slot cua game nay (/data/games/<id>/), cac game khac giu nguyen */
    if (!err[0]) {
        ensure_init();
        xSemaphoreTake(s_mx, portMAX_DELAY);
        if (gen != s_gen || igen != s_igen) strlcpy(err, "reset", sizeof(err));   /* 5.0.0: Dat lai trong luc tai -> bo goi */
        else if (!slot_put(DL_TMP, j, e->id)) strlcpy(err, "fs", sizeof(err));
        xSemaphoreGive(s_mx);
    }
    cJSON_Delete(j);
    unlink(DL_TMP);
    ESP_LOGI(TAG, "install %s: %s", e->id, err[0] ? err : "ok");
    set_state(err[0] ? FD_GAME_ERROR : FD_GAME_DONE, err[0] ? err : NULL, true);
    vTaskDelete(NULL);
}

bool fd_game_install(const fd_game_entry_t *e)
{
    if (!e || !e->supported || !safe_id(e->id) || !safe_path(e->path) || !is_hex64(e->sha256)) return false;
    if (!begin(FD_GAME_DOWNLOADING, true)) return false;
    s_job = *e;
    if (!fd_net_is_connected()) { set_state(FD_GAME_ERROR, "no_wifi", true); return true; }
    if (xTaskCreate(install_task, "fd_game", 8192, NULL, 3, NULL) != pdPASS) set_state(FD_GAME_ERROR, "nomem", true);
    return true;
}
