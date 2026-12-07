/* 5.7.0 Tro ly AI > Thiet lap: man cau hinh DUY NHAT cua Tro ly AI tren may (backend khong con luu ten / ngon ngu / che do).
 * Hien TRUOC MOI LAN vao Tro ly AI (ui_nav chuyen FD_SCR_ASSIST qua man nay). Chon: ten tro ly (mon san, cham doi),
 * ngon ngu tra loi (Tieng Viet | English | Francais), che do hoi thoai (Lien tuc = auto | Nhan giu = manual), vai tro
 * (Gia su | Tro chuyen | Hoi bai); [Bat dau] luu NVS roi vao man Tro ly AI. fd_assist doc lai NVS khi ket noi va gui
 * {"assistant":{name,lang,mode,role}} trong WebSocket hello cho xiaozhi-esp32-server.
 * NVS (namespace fd): ai_setup_done u8, ai_name str (mac dinh "FDict Ai"), ai_lang vi|en|fr (vi),
 * ai_mode auto|manual (auto), ai_role tutor|friend|quiz (tutor), ai_show_text u8 0|1 (0: chi hien mat + mieng, khong chu; 1: them
 * STT + cau tra loi o day man).
 * Nut cung: Nut 1 = ten, Nut 2 = ngon ngu, Nut 3 = che do (giu Nut 3 = vai tro), Nut 4 = Bat dau (giu Nut 4 = bat / tat Hien chu). Vuot mep / giu Nut 1 =
 * ve man truoc (ui_nav), khong luu. Gia tri luu o RAM (cache) de ham doc an toan goi tu task Berry (khong cham NVS
 * ngoai lan doc dau o task LVGL). */
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "fd_fonts.h"
#include "nvs.h"
#include "ui_priv.h"

#define NVS_NS     "fd"
#define K_DONE     "ai_setup_done"
#define K_NAME     "ai_name"
#define K_LANG     "ai_lang"
#define K_MODE     "ai_mode"
#define K_ROLE     "ai_role"
#define K_TEXT     "ai_show_text"
#define DEF_NAME   "FDict Ai"
#define DEF_LANG   "vi"
#define DEF_MODE   "auto"
#define DEF_ROLE   "tutor"
#define NAME_CAP   32
#define GRP_MODE   2
#define GRP_TEXT   3

enum { ACT_NAME = 1, ACT_LANG, ACT_ROLE };

static const char *TAG = "assist_setup";

/* Ten co san de chon nhanh tren man nho (khong can go phim). Toi da 24 ky tu (gioi han cua may chu xiaozhi). */
static const char *const NAMES[] = {
    DEF_NAME, "FDict", "Mimi", "B\u1ea1n H\u1ecdc", "Tr\u1ee3 l\u00fd AI",
};
#define NNAMES ((int)(sizeof(NAMES) / sizeof(NAMES[0])))

static const char *const LANG_ID[] = {"vi", "en", "fr"};
static const char *const LANG_LABEL[] = {"Ti\u1ebfng Vi\u1ec7t", "English", "Fran\u00e7ais"};   /* ten rieng, khong dich theo giao dien */
static const char *const ROLE_ID[] = {"tutor", "friend", "quiz"};
#define NLANG 3
#define NROLE 3

typedef struct {
    bool done;
    char name[NAME_CAP];
    char lang[4];   /* "vi" | "en" | "fr" */
    char mode[8];   /* "auto" | "manual" */
    char role[8];   /* "tutor" | "friend" | "quiz" */
    bool show_text; /* hien STT + cau tra loi duoi mat (mac dinh tat) */
} cfg_t;

static cfg_t s_cfg;
static bool s_loaded;
static lv_obj_t *s_body;
static char s_name[NAME_CAP];
static int s_lang_i, s_role_i;
static bool s_manual, s_starting, s_text;   /* lua chon dang hien tren man (chua luu) */

static bool ui_en(void) { return fd_i18n_get_lang() != FD_LANG_VI; }
#define T(vi, en) (ui_en() ? (en) : (vi))
/* Chuoi moi: day du 3 ngon ngu cua bang i18n (vi | en | fr). */
#define T3(vi, en, fr) (fd_i18n_get_lang() == FD_LANG_VI ? (vi) : (fd_i18n_get_lang() == FD_LANG_FR ? (fr) : (en)))

static int idx_of(const char *const *tab, int n, const char *v)
{
    for (int i = 0; i < n; i++) if (v && !strcmp(tab[i], v)) return i;
    return -1;
}

/* ---------- NVS (fd/ai_*) ---------- */
static void cfg_defaults(void)
{
    memset(&s_cfg, 0, sizeof(s_cfg));
    strlcpy(s_cfg.name, DEF_NAME, sizeof(s_cfg.name));
    strlcpy(s_cfg.lang, DEF_LANG, sizeof(s_cfg.lang));
    strlcpy(s_cfg.mode, DEF_MODE, sizeof(s_cfg.mode));
    strlcpy(s_cfg.role, DEF_ROLE, sizeof(s_cfg.role));
}

/* Doc NVS lan dau (khoa chua co khi bat may lan dau -> mac dinh, khong loi). Goi trong task LVGL. */
static void cfg_load(void)
{
    cfg_defaults();
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint8_t d = 0;
        if (nvs_get_u8(h, K_DONE, &d) == ESP_OK) s_cfg.done = d == 1;
        uint8_t tx = 0;
        if (nvs_get_u8(h, K_TEXT, &tx) == ESP_OK) s_cfg.show_text = tx == 1;   /* khoa chua co / loi -> TAT */
        char buf[NAME_CAP];
        size_t n = sizeof(buf);
        if (nvs_get_str(h, K_NAME, buf, &n) == ESP_OK && buf[0]) strlcpy(s_cfg.name, buf, sizeof(s_cfg.name));
        char l[4];
        n = sizeof(l);
        if (nvs_get_str(h, K_LANG, l, &n) == ESP_OK && idx_of(LANG_ID, NLANG, l) >= 0) strlcpy(s_cfg.lang, l, sizeof(s_cfg.lang));
        char m[8];
        n = sizeof(m);
        if (nvs_get_str(h, K_MODE, m, &n) == ESP_OK && (!strcmp(m, "auto") || !strcmp(m, "manual"))) strlcpy(s_cfg.mode, m, sizeof(s_cfg.mode));
        char r[8];
        n = sizeof(r);
        if (nvs_get_str(h, K_ROLE, r, &n) == ESP_OK && idx_of(ROLE_ID, NROLE, r) >= 0) strlcpy(s_cfg.role, r, sizeof(s_cfg.role));
        nvs_close(h);
    }
    /* Ten mac dinh cu: doi dung chuoi cu, khong doi ten nguoi dung dat. */
    if (!strcmp(s_cfg.name, "Ethics assistant")) {
        strlcpy(s_cfg.name, DEF_NAME, sizeof(s_cfg.name));
        if (nvs_open(NVS_NS, NVS_READWRITE, &h) == ESP_OK) {
            (void)nvs_set_str(h, K_NAME, s_cfg.name);
            (void)nvs_commit(h);
            nvs_close(h);
        }
    }
    s_loaded = true;
}

static void cfg_ensure(void)
{
    if (!s_loaded) cfg_load();
}

static esp_err_t cfg_save(const char *name, const char *lang, const char *mode, const char *role, bool show_text)
{
    strlcpy(s_cfg.name, name && name[0] ? name : DEF_NAME, sizeof(s_cfg.name));
    strlcpy(s_cfg.lang, lang, sizeof(s_cfg.lang));
    strlcpy(s_cfg.mode, mode, sizeof(s_cfg.mode));
    strlcpy(s_cfg.role, role, sizeof(s_cfg.role));
    s_cfg.show_text = show_text;
    s_cfg.done = true;   /* cache cap nhat ngay: neu NVS loi van vao duoc Tro ly, lan sau hoi lai */
    s_loaded = true;
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = nvs_set_str(h, K_NAME, s_cfg.name);
    if (e == ESP_OK) e = nvs_set_str(h, K_LANG, s_cfg.lang);
    if (e == ESP_OK) e = nvs_set_str(h, K_MODE, s_cfg.mode);
    if (e == ESP_OK) e = nvs_set_str(h, K_ROLE, s_cfg.role);
    if (e == ESP_OK) e = nvs_set_u8(h, K_TEXT, s_cfg.show_text ? 1 : 0);
    if (e == ESP_OK) e = nvs_set_u8(h, K_DONE, 1);
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

bool fd_assist_setup_done(void)
{
    cfg_ensure();
    return s_cfg.done;
}

void fd_assist_setup_get_name(char *out, size_t cap)
{
    if (!out || !cap) return;
    cfg_ensure();
    strlcpy(out, s_cfg.name, cap);
}

void fd_assist_setup_get_lang(char *out, size_t cap)
{
    if (!out || !cap) return;
    cfg_ensure();
    strlcpy(out, s_cfg.lang, cap);
}

void fd_assist_setup_get_mode(char *out, size_t cap)
{
    if (!out || !cap) return;
    cfg_ensure();
    strlcpy(out, s_cfg.mode, cap);
}

void fd_assist_setup_get_role(char *out, size_t cap)
{
    if (!out || !cap) return;
    cfg_ensure();
    strlcpy(out, s_cfg.role, cap);
}

bool fd_assist_setup_get_show_text(void)
{
    cfg_ensure();
    return s_cfg.show_text;
}

/* ---------- man hinh ---------- */
static void populate(void);

static void rebuild_async(void *a)
{
    (void)a;
    if (s_body) populate();   /* dung lai ngoai callback nut; man da roi -> s_body = NULL */
}

static void name_next(void)
{
    int i = -1;
    for (int k = 0; k < NNAMES; k++) if (!strcmp(s_name, NAMES[k])) { i = k; break; }
    strlcpy(s_name, NAMES[(i + 1) % NNAMES], sizeof(s_name));   /* ten la (chua co trong danh sach) -> ve ten dau */
    lv_async_call(rebuild_async, NULL);
}

static void lang_next(void)
{
    s_lang_i = (s_lang_i + 1) % NLANG;
    lv_async_call(rebuild_async, NULL);
}

static void role_next(void)
{
    s_role_i = (s_role_i + 1) % NROLE;
    lv_async_call(rebuild_async, NULL);
}

static void mode_set(bool manual)
{
    s_manual = manual;
    lv_async_call(rebuild_async, NULL);
}

static void text_set(bool on)
{
    s_text = on;
    lv_async_call(rebuild_async, NULL);
}

static void start_now(void)
{
    if (s_starting) return;
    s_starting = true;
    esp_err_t e = cfg_save(s_name, LANG_ID[s_lang_i], s_manual ? "manual" : "auto", ROLE_ID[s_role_i], s_text);
    if (e != ESP_OK) ESP_LOGW(TAG, "luu NVS that bai: %s", esp_err_to_name(e));
    ESP_LOGI(TAG, "setup xong: ten=%s ngon ngu=%s che do=%s vai tro=%s chu=%d", s_cfg.name, s_cfg.lang, s_cfg.mode, s_cfg.role, s_cfg.show_text);
    fd_ui_show(FD_SCR_ASSIST);
}

static void cycle_cb(lv_event_t *e)
{
    switch ((int)(intptr_t)lv_event_get_user_data(e)) {
    case ACT_NAME: name_next(); break;
    case ACT_LANG: lang_next(); break;
    case ACT_ROLE: role_next(); break;
    default: break;
    }
}

static void opt_cb(lv_event_t *e)
{
    int v = (int)(intptr_t)lv_event_get_user_data(e);
    if ((v >> 4) == GRP_MODE) mode_set((v & 15) == 1);
    else if ((v >> 4) == GRP_TEXT) text_set((v & 15) == 1);
}

static void start_cb(lv_event_t *e) { (void)e; start_now(); }

/* Hang "nhan + nut hien gia tri hien tai"; cham de doi sang gia tri ke tiep (cung cot nhan voi ui_setup_opt_row). */
static void cycle_row(lv_obj_t *sc, const char *label, const char *value, int act)
{
    bool por = lv_display_get_horizontal_resolution(NULL) < lv_display_get_vertical_resolution(NULL);
    lv_obj_t *r = lv_obj_create(sc);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 6, 0);
    lv_obj_set_scrollable(r, false);
    lv_obj_t *l = lv_label_create(r);
    lv_obj_set_style_text_color(l, lv_color_hex(FD_COLOR_TEXT_MUTED), 0);
    lv_obj_set_width(l, por ? 56 : 92);
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_line_space(l, -3, 0);
    lv_label_set_text(l, label);
    lv_obj_t *b = lv_button_create(r);
    lv_obj_set_height(b, por ? 36 : 34);
    lv_obj_set_flex_grow(b, 1);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), 0);
    lv_obj_set_style_border_width(b, 2, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(FD_COLOR_PRIMARY), 0);
    lv_obj_set_style_pad_hor(b, 8, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(b, 4, 0);
    lv_obj_t *nl = lv_label_create(b);   /* gia tri dang chon */
    lv_obj_set_style_text_color(nl, lv_color_hex(FD_COLOR_TEXT), 0);
    lv_obj_set_flex_grow(nl, 1);
    lv_label_set_long_mode(nl, LV_LABEL_LONG_DOT);
    lv_label_set_text(nl, value);
    lv_obj_t *ar = lv_label_create(b);
    lv_obj_set_style_text_color(ar, lv_color_hex(FD_COLOR_PRIMARY_TEXT), 0);
    lv_label_set_text(ar, LV_SYMBOL_RIGHT);
    lv_obj_add_event_cb(b, cycle_cb, LV_EVENT_CLICKED, (void *)(intptr_t)act);
}

static const char *role_label(int i)
{
    switch (i) {
    case 1: return T("Tr\u00f2 chuy\u1ec7n", "Friend");
    case 2: return T("H\u1ecfi b\u00e0i", "Quiz");
    default: return T("Gia s\u01b0", "Tutor");
    }
}

static void populate(void)
{
    lv_obj_clean(s_body);
    lv_obj_t *sc = ui_setup_begin(s_body, T3("Thi\u1ebft l\u1eadp FDict AI", "FDict AI setup", "R\u00e9glages FDict AI"));
    cycle_row(sc, T("T\u00ean", "Name"), s_name, ACT_NAME);
    cycle_row(sc, T("Ng\u00f4n ng\u1eef", "Language"), LANG_LABEL[s_lang_i], ACT_LANG);
    const char *const MODE[2] = {T("Li\u00ean t\u1ee5c", "Auto"), T("Nh\u1ea5n gi\u1eef", "Hold")};
    ui_setup_opt_row(sc, T("Ch\u1ebf \u0111\u1ed9", "Mode"), MODE, 2, s_manual ? 1 : 0, opt_cb, GRP_MODE, UI_OPT_WIDE);
    cycle_row(sc, T("Vai tr\u00f2", "Role"), role_label(s_role_i), ACT_ROLE);
    const char *const TXT[2] = {T3("T\u1eaft", "Off", "Non"), T3("B\u1eadt", "On", "Oui")};   /* Hien chu: STT + cau tra loi duoi mat */
    ui_setup_opt_row(sc, T3("Hi\u1ec7n ch\u1eef", "Show text", "Texte"), TXT, 2, s_text ? 1 : 0, opt_cb, GRP_TEXT, UI_OPT_WIDE);
    lv_obj_t *h = ui_label_create(sc, T3("N\u00fat 1-3: \u0111\u1ed5i \u00b7 Gi\u1eef N\u00fat 3: vai tr\u00f2 \u00b7 Gi\u1eef N\u00fat 4: hi\u1ec7n ch\u1eef \u00b7 N\u00fat 4: B\u1eaft \u0111\u1ea7u",
                                         "Buttons 1-3: change \u00b7 Hold 3: role \u00b7 Hold 4: text \u00b7 4: Start",
                                         "Boutons 1-3 : changer \u00b7 Maintenir 3 : r\u00f4le \u00b7 Maintenir 4 : texte \u00b7 4 : D\u00e9marrer"),
                                  &fd_font_noto_12, FD_COLOR_TEXT_MUTED);
    lv_obj_set_width(h, lv_pct(100));
    lv_label_set_long_mode(h, LV_LABEL_LONG_WRAP);
    ui_setup_start(s_body, start_cb);
}

static void build(lv_obj_t *scr)
{
    cfg_ensure();
    strlcpy(s_name, s_cfg.name, sizeof(s_name));
    s_lang_i = idx_of(LANG_ID, NLANG, s_cfg.lang);
    if (s_lang_i < 0) s_lang_i = 0;
    s_role_i = idx_of(ROLE_ID, NROLE, s_cfg.role);
    if (s_role_i < 0) s_role_i = 0;
    s_manual = !strcmp(s_cfg.mode, "manual");
    s_text = s_cfg.show_text;
    s_starting = false;
    s_body = ui_page_create(scr);
    populate();
}

static void destroy(void)
{
    s_body = NULL;   /* khong co timer / layer_top; lv_async_call dang cho se thay s_body NULL va bo qua */
    s_starting = false;
}

static bool on_button(const fd_evt_button_t *b)
{
    int pos = ui_btn_user_pos(b->index);
    /* giu Nut 3 = doi vai tro; giu Nut 4 = Hien chu; giu Nut 1 = quay lai, giu Nut 2 = bang nhanh (ui_nav) nen khong nuot o day */
    if (b->action == FD_BTN_LONG_PRESS && pos == 2) {
        if (s_body) role_next();
        return true;
    }
    if (b->action == FD_BTN_LONG_PRESS && pos == 3) {   /* giu Nut 4 = bat / tat Hien chu */
        if (s_body) text_set(!s_text);
        return true;
    }
    if (b->action != FD_BTN_CLICK) return false;
    if (!s_body) return true;
    switch (pos) {
    case 0: name_next(); break;
    case 1: lang_next(); break;
    case 2: mode_set(!s_manual); break;
    case 3: start_now(); break;
    default: break;
    }
    return true;
}

const ui_screen_t g_scr_assistant_setup = {
    .name = "assistant_setup", .parent = FD_SCR_HOME, .build = build, .destroy = destroy, .on_button = on_button,
};