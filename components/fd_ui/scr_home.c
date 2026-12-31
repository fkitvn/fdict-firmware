/* Home (khong header co dinh, 320x240 ngang; 14:36 19/10: dong trang thai luon hien):
 *            [logo FD]  [wifi]  [pin %]          (hang tren can giua, theo luong trang, cao 28 px)
 *        (dong trang thai can giua: chu + 👌)    (Noto 14 = 20 px; cham -> man WiFi tru khi READY)
 *   luoi 3 cot (Fluent Emoji 3D 48px + nhan Noto 14):
 *     Chinh ta   | Phan loai tu | Luyen tap      (4.5.3: khoi tu vung len dau)
 *     Dien tu    | Sap xep      | Nghe
 *     Lat tu     | Tu dien      | tinh nang (Bam gio, Nhai lai, Hung tu, Ban bong)
 *     Dong bo    | Thong ke     | Cai dat
 * 20/10: trang Home CUON DOC (khong con vua khit 228 px).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "fd_batt.h"
#include "fd_fonts.h"
#include "esp_log.h"
#include "fd_deck.h"
#include "fd_net.h"
#include "fd_ota.h"
#include "fd_sync.h"
#include "fd_feature.h"
#include "ui_priv.h"

static lv_obj_t *s_stat;   /* hang trang thai (chu + icon): vung cham + ext 10 px, clickable tru khi READY */
static lv_obj_t *s_hint;   /* chu trang thai */
static lv_obj_t *s_ok;     /* emoji 👌 (anh 16x16), chi hien khi READY */
static lv_obj_t *s_wifi;
static lv_obj_t *s_batt;
static lv_obj_t *s_grid;
static int32_t s_tile_w;
static lv_obj_t *s_ft_btn[FD_FEAT_LIST_MAX];
static lv_obj_t *s_ft_lbl[FD_FEAT_LIST_MAX];
static fd_feature_entry_t s_ft[FD_FEAT_LIST_MAX];
static int s_ft_n;
static char s_dl_id[FD_FEAT_ID_LEN];
static lv_obj_t *s_feat_ovl;
static lv_obj_t *s_feat_lbl;
static lv_timer_t *s_feat_tmr;
static fd_feature_state_t s_feat_seen;
static uint32_t s_feat_seq;
static bool s_feat_toast;
static bool s_feat_net;
static bool s_feat_pair;

LV_IMAGE_DECLARE(img_logo);   /* mark FD 28x28 (img_logo.c, dung chung bang nhanh) */
LV_IMAGE_DECLARE(img_ok_hand);   /* U+1F44C 16x16 (img_ok_hand.c, Noto Emoji Apache-2.0) - font khong co glyph emoji */

/* Icon o: Microsoft Fluent Emoji 3D (MIT) 48x48 RGB565A8, sinh boi tools/icons/gen_icons.py */
LV_IMAGE_DECLARE(img_tile_flashcard);
LV_IMAGE_DECLARE(img_tile_study);
LV_IMAGE_DECLARE(img_tile_sync);
LV_IMAGE_DECLARE(img_tile_stats);
LV_IMAGE_DECLARE(img_tile_settings);
LV_IMAGE_DECLARE(img_tile_sentence);   /* 2.1.7 Fluent "Puzzle piece" */
LV_IMAGE_DECLARE(img_tile_wordtype);   /* 2.3.6 Fluent "Label" - Phan loai tu */
LV_IMAGE_DECLARE(img_tile_cloze);      /* 2.3.6 Fluent "Pencil" - Dien tu */
LV_IMAGE_DECLARE(img_tile_dict);       /* 2.3.6 Fluent "Open book" - Tu dien */
LV_IMAGE_DECLARE(img_tile_listen);     /* Fluent "Speaker high volume" - Nghe */
LV_IMAGE_DECLARE(img_tile_repeat);     /* Fluent "Studio microphone" - Nhai lai */
LV_IMAGE_DECLARE(img_game_basket);
LV_IMAGE_DECLARE(img_game_check);
LV_IMAGE_DECLARE(img_game_joystick);
LV_IMAGE_DECLARE(img_game_paw);
LV_IMAGE_DECLARE(img_game_zap);
LV_IMAGE_DECLARE(img_game_robot);
LV_IMAGE_DECLARE(img_game_video);
LV_IMAGE_DECLARE(img_game_heart);
LV_IMAGE_DECLARE(img_game_clock);
LV_IMAGE_DECLARE(img_tile_spell);      /* 4.5.3 Fluent "Input latin letters" - Chinh ta */

static const struct {
    const lv_image_dsc_t *icon;
    const char *label;
    fd_scr_t target;
} TILES[] = {
    {&img_tile_spell, "SPELLING", FD_SCR_SPELL},
    {&img_tile_wordtype, "WORD_TYPE", FD_SCR_POS},
    {&img_tile_study, "PRACTICE", FD_SCR_PRACTICE},
    {&img_tile_sentence, "SENTENCE", FD_SCR_SENTENCE},
    {&img_tile_listen, "LISTEN", FD_SCR_LISTEN},
    {&img_tile_cloze, "FILL_BLANK", FD_SCR_CLOZE},
    {&img_tile_flashcard, "FLASH_CARD", FD_SCR_FLASHCARD},
    {&img_tile_dict, "DICTIONARY", FD_SCR_DICT},
    {&img_tile_sync, "SYNC", FD_SCR_SYNC},
    {&img_tile_stats, "STATISTICS", FD_SCR_STATS},
    {&img_tile_settings, "SETTINGS", FD_SCR_SETTINGS},
};
#define FEAT_INSERT 8 /* sau Lat tu va Tu dien */

static int feat_rank(const char *id)
{
    static const char *const k[] = {"timer", "shadow", "word-hunt", "assistant", "catch", "balloon-pop"};
    for (int i = 0; i < 6; i++) if (id && !strcmp(id, k[i])) return i;
    return 6;
}

static int feat_cmp(const void *a, const void *b)
{
    const fd_feature_entry_t *x = a, *y = b;
    int d = feat_rank(x->id) - feat_rank(y->id);
    return d ? d : strcmp(x->id, y->id);
}

static int feat_ver_cmp(const char *a, const char *b)
{
    for (;;) {
        unsigned long na = 0, nb = 0;
        while (*a >= '0' && *a <= '9') na = na * 10 + (unsigned long)(*a++ - '0');
        while (*b >= '0' && *b <= '9') nb = nb * 10 + (unsigned long)(*b++ - '0');
        if (na != nb) return na < nb ? -1 : 1;
        if (!*a && !*b) return 0;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
}

static bool feat_ready(const fd_feature_entry_t *e)
{
    char local[FD_FEAT_VER_LEN];
    if (!e || !fd_feature_local(e->id, local, sizeof(local))) return false;
    if (fd_feature_is_broken(e->id, local)) return strcmp(e->version, local) == 0;
    return feat_ver_cmp(local, e->version) >= 0;
}

static const lv_image_dsc_t *feat_icon(const char *icon)
{
    if (icon && !strcmp(icon, "mic")) return &img_tile_repeat;
    if (icon && !strcmp(icon, "basket")) return &img_game_basket;
    if (icon && !strcmp(icon, "check")) return &img_game_check;
    if (icon && !strcmp(icon, "joystick")) return &img_game_joystick;
    if (icon && !strcmp(icon, "paw")) return &img_game_paw;
    if (icon && !strcmp(icon, "zap")) return &img_game_zap;
    if (icon && !strcmp(icon, "clock")) return &img_game_clock;
    if (icon && !strcmp(icon, "robot")) return &img_game_robot;
    if (icon && !strcmp(icon, "video")) return &img_game_video;   /* 5.7.8 Video ngu canh (Word Hunt) */
    if (icon && !strcmp(icon, "heart")) return &img_game_heart;   /* 5.8.7 Video yeu thich */
    return &img_tile_repeat;
}

static int feat_index(const char *id)
{
    if (!id || !id[0]) return -1;
    for (int i = 0; i < s_ft_n; i++) if (!strcmp(s_ft[i].id, id)) return i;
    return -1;
}

static void open_feature(const fd_feature_entry_t *e)
{
    if (!e) return;
    if (!strcmp(e->type, "shadow")) fd_ui_show(FD_SCR_SHADOW);
    else fd_ui_open_berry(e->id);   /* berry + assistant: tai goi nhu tinh nang khac, chay script */
}

static void kick_sync_if_idle(void)
{
    if (!fd_net_is_connected() || !fd_ota_is_paired()) return;
    fd_sync_status_t sst;
    fd_sync_get(&sst);
    if (sst.state != FD_SYNC_CHECKING && sst.state != FD_SYNC_PUSHING && sst.state != FD_SYNC_PULLING) {
        fd_sync_check();
    }
}

/* Danh sach cu chi co Nhai lai. OTA giu file do va xoa danh sach tro choi, nen can dong bo lai mot lan. */
static bool s_catalog_sync;

static void kick_catalog_sync(void)
{
    if (s_catalog_sync) return;
    for (int i = 0; i < s_ft_n; i++) if (!strcmp(s_ft[i].type, "berry")) return;
    if (!fd_net_is_connected() || !fd_ota_is_paired()) return;
    fd_sync_status_t sst;
    fd_sync_get(&sst);
    if (sst.state == FD_SYNC_CHECKING || sst.state == FD_SYNC_PUSHING || sst.state == FD_SYNC_PULLING) return;
    s_catalog_sync = true;
    kick_sync_if_idle();
}

static void feat_tiles_build(void);

static void feat_paint_one(int i)
{
    if (i < 0 || i >= s_ft_n || !s_ft_btn[i] || !s_ft_lbl[i]) return;
    char local[FD_FEAT_VER_LEN];
    bool have = fd_feature_local(s_ft[i].id, local, sizeof(local));
    bool online = fd_net_is_connected() && fd_ota_is_paired();
    if (!s_ft[i].supported) {
        if (have && !online) {
            lv_obj_set_style_opa(s_ft_btn[i], LV_OPA_COVER, 0);
            lv_label_set_text(s_ft_lbl[i], fd_i18n_feat_loc(s_ft[i].id, s_ft[i].name_l, s_ft[i].name));
            return;
        }
        char nm[48];
        snprintf(nm, sizeof(nm), _("GAME_NEED_FW"), s_ft[i].min_fw[0] ? s_ft[i].min_fw : "?");
        lv_obj_set_style_opa(s_ft_btn[i], LV_OPA_40, 0);
        lv_label_set_text(s_ft_lbl[i], nm);
        return;
    }
    bool ready = feat_ready(&s_ft[i]);
    if (have && !online) ready = true;
    lv_obj_set_style_opa(s_ft_btn[i], ready ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_label_set_text(s_ft_lbl[i], ready || !have ? fd_i18n_feat_loc(s_ft[i].id, s_ft[i].name_l, s_ft[i].name) : _("GAME_NEED_UPDATE"));
}

static void feat_paint_all(void)
{
    for (int i = 0; i < s_ft_n; i++) feat_paint_one(i);
}

static void feature_tick(void);

static void feat_tmr_cb(lv_timer_t *t) { (void)t; feature_tick(); }

static void feat_ovl_start(const char *msg)
{
    if (!s_feat_ovl) s_feat_ovl = ui_loading_open(msg, &s_feat_lbl);
    else ui_loading_set(s_feat_lbl, msg);
    if (!s_feat_tmr) s_feat_tmr = lv_timer_create(feat_tmr_cb, 100, NULL);
}

static void feat_ovl_close(void)
{
    if (s_feat_tmr) { lv_timer_delete(s_feat_tmr); s_feat_tmr = NULL; }
    ui_loading_close(&s_feat_ovl);
    s_feat_lbl = NULL;
}

static void open_feature_async(void *arg)
{
    int i = feat_index((const char *)arg);
    if (i >= 0) open_feature(&s_ft[i]);
}

static void feat_click(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= s_ft_n || s_feat_ovl) return;
    fd_feature_entry_t *fe = &s_ft[i];
    fd_feature_status_t st;
    fd_feature_get(&st);
    if (st.state == FD_FEAT_DOWNLOADING) {
        char t[48];
        snprintf(t, sizeof(t), _("GAME_DL_PCT"), st.pct);
        feat_ovl_start(t);
        return;
    }
    bool have = fd_feature_local(fe->id, NULL, 0);
    bool online = fd_net_is_connected();
    if (!fd_ota_is_paired()) {
        if (have) open_feature(fe);
        else fd_ui_toast(_("PAIR_TO_STUDY"));
        return;
    }
    if (!online) {
        if (have) open_feature(fe);
        else fd_ui_toast(_("FEATURE_WIFI"));
        return;
    }
    if (!fe->supported) {
        if (have) open_feature(fe);
        else {
            char t[64];
            snprintf(t, sizeof(t), _("GAME_NEED_FW"), fe->min_fw[0] ? fe->min_fw : "?");
            fd_ui_toast(t);
        }
        return;
    }
    if (feat_ready(fe)) {
        open_feature(fe);
        return;
    }
    s_feat_toast = false;
    strlcpy(s_dl_id, fe->id, sizeof(s_dl_id));
    if (fd_feature_install(fe)) {
        s_feat_seen = FD_FEAT_DOWNLOADING;
        char t[48];
        snprintf(t, sizeof(t), _("GAME_DL_PCT"), 0);
        feat_ovl_start(t);
        feat_paint_one(i);
    } else {
        fd_ui_toast(_("GAME_BUSY"));
    }
}

static void feature_tick(void)
{
    if (!s_grid) return;
    kick_catalog_sync();
    bool online = fd_net_is_connected(), paired = fd_ota_is_paired();
    if (online != s_feat_net || paired != s_feat_pair) {
        s_feat_net = online;
        s_feat_pair = paired;
        if (!fd_feature_has_list() && online && paired) kick_sync_if_idle();
        feat_paint_all();
    }
    fd_feature_status_t st;
    fd_feature_get(&st);
    if (st.state == s_feat_seen && st.list_seq == s_feat_seq && st.state != FD_FEAT_DOWNLOADING) return;
    bool list_changed = st.list_seq != s_feat_seq;
    s_feat_seen = st.state;
    s_feat_seq = st.list_seq;
    if (list_changed) feat_tiles_build();
    int di = feat_index(s_dl_id);
    if (st.state == FD_FEAT_DOWNLOADING) {
        char t[48];
        snprintf(t, sizeof(t), _("GAME_DL_PCT"), st.pct);
        if (di >= 0 && s_ft_lbl[di]) {
            lv_obj_set_style_opa(s_ft_btn[di], LV_OPA_40, 0);
            lv_label_set_text(s_ft_lbl[di], t);
        }
        if (s_feat_lbl) ui_loading_set(s_feat_lbl, t);
        return;
    }
    if (st.state == FD_FEAT_DONE) {
        bool had_ovl = s_feat_ovl != NULL;
        static char open_id[FD_FEAT_ID_LEN];
        strlcpy(open_id, s_dl_id, sizeof(open_id));
        s_dl_id[0] = 0;
        feat_ovl_close();
        feat_paint_all();
        if (had_ovl && open_id[0]) lv_async_call(open_feature_async, open_id);
        return;
    }
    if (st.state == FD_FEAT_ERROR && st.install) {
        bool had_ovl = s_feat_ovl != NULL;
        feat_ovl_close();
        feat_paint_all();
        s_dl_id[0] = 0;
        if (had_ovl || !s_feat_toast) {
            s_feat_toast = true;
            fd_ui_toast(!strcmp(st.err, "no_wifi") ? _("FEATURE_WIFI") : _("FEATURE_FAIL"));
        }
        return;
    }
    feat_paint_all();
}

static void go_cb(lv_event_t *e)
{
    fd_scr_t target = (fd_scr_t)(intptr_t)lv_event_get_user_data(e);
    fd_ui_show(target);
}

static void refresh(void)
{
    lv_obj_set_style_text_color(s_wifi, ui_wifi_color(), 0);
    ui_wifi_slash_sync(s_wifi, !fd_net_is_connected() && fd_net_state() != FD_NET_CONNECTING);   /* chua ket noi -> wifi gach cheo */
    ui_batt_label_update(s_batt);
    /* Trang thai: READY (da ket noi WiFi, khong xet gio SNTP) > dang ket noi > chua co mang luu > mat WiFi */
    /* 23/10: them trang thai ghep thiet bi (fd_ota_is_paired) + dong bo (fd_deck: outbox cho gui / bo tu da luu) */
    const char *txt;
    lv_color_t col = lv_color_hex(FD_COLOR_ALERT);
    bool tap = true, ready = false;
    fd_deck_status_t dk;
    fd_deck_get(&dk);   /* chi doc trang thai co san, khong goi mang (dk.outbox = ket qua cho gui) */
    /* 4.1.10: so tu offline lay tu KHO TU DONG BO fd_sync (ss.words = so tu dang nap trong kho tren may, cap nhat
     * ngay khi dong bo xong / xoa kho). Truoc day dung fd_deck.have (bo cu, khong con duoc tai) -> luon bao chua co du lieu. */
    fd_sync_status_t ss;
    fd_sync_get(&ss);   /* doc duoi mutex fd_sync; refresh chay trong task LVGL (on_tick 1 s + on_event + build) */
    bool have_words = ss.have && ss.words > 0;
    static int s_logged_words = -1;
    if (ss.words != s_logged_words) { s_logged_words = ss.words; ESP_LOGI("scr_home", "kho tu dong bo: %d tu -> %s", ss.words, have_words ? "san sang hoc offline" : "chua co du lieu offline"); }
    char syn[48];
    if (dk.outbox > 0) snprintf(syn, sizeof(syn), _("SYNC_PENDING_N"), dk.outbox);
    else snprintf(syn, sizeof(syn), "%s", have_words ? _("OFFLINE_DATA_READY") : _("NO_OFFLINE_DATA_YET"));
    static char buf[96];
    /* 4.1.10: Home KHONG hien gio dong bo nua. Co tu trong kho (>0) -> chi 'San sang de hoc ngoai tuyen' (ca khi co
     * hay mat WiFi; trang thai WiFi van xem o icon WiFi tren thanh trang thai). 0 tu: co WiFi -> 'Chua co du lieu offline',
     * mat WiFi -> chu trang thai WiFi (cham de mo WiFi). Ket qua cho gui (fd_deck outbox) van uu tien hien 'Cho dong bo N'. */
    if (have_words) {
        txt = syn;
        col = lv_palette_darken(LV_PALETTE_GREEN, 2);
        tap = !fd_net_is_connected();   /* mat WiFi: van cham de mo man WiFi */
        ready = fd_net_is_connected() && fd_ota_is_paired() && dk.outbox == 0;
    } else if (fd_net_is_connected()) {
        bool paired = fd_ota_is_paired();
        if (paired) snprintf(buf, sizeof(buf), "%s", syn);
        else snprintf(buf, sizeof(buf), "%s · %s", _("NOT_PAIRED"), syn);
        txt = buf;
        if (paired) col = lv_palette_darken(LV_PALETTE_GREEN, 2);
        tap = false;
        ready = paired && dk.outbox == 0;
    } else {
        const char *w = fd_net_state() == FD_NET_CONNECTING ? _("CONNECTING_TO_WIFI")
                      : !fd_net_saved_count() ? _("TAP_TO_SETUP_WIFI")
                      : _("WIFI_LOST_TAP_TO_OPEN");
        if (dk.outbox > 0) { snprintf(buf, sizeof(buf), "%s · %s", w, syn); txt = buf; }
        else txt = w;
    }
    if (strcmp(lv_label_get_text(s_hint), txt) != 0) { lv_label_set_text(s_hint, txt); ESP_LOGD("scr_home", "trang thai: %s", txt); }
    lv_obj_set_style_text_color(s_hint, col, 0);
    lv_obj_set_hidden(s_ok, !ready);
    lv_obj_set_clickable(s_stat, tap);   /* cham duoc tru khi READY */
}

/* Luoi o: kich thuoc px co dinh (khong dung %): 2 hang x TILE_H + khe TILE_GAP_ROW */
#define TILE_H        76
#define TILE_H_PORT   84   /* doc 240: icon 48 + 2 dong Noto 14 (20 px, line_space -4), pad 0 */
#define TILE_GAP_ROW_PORT 0   /* doc: 28 + 4 + 20 + 4 + 3 x 84 = 308 px = 320 - 2 x 6, khong cuon */
#define TILE_GAP_ROW  16
#define TILE_GAP_COL  8
#define BODY_PAD      6   /* = pad cua ui_page_create */

static void tile(lv_obj_t *grid, int i, int32_t tile_w)
{
    lv_obj_t *b = lv_button_create(grid);
    /* O phang: bo het style theme (nen amber, shadow, outline focus, grow/recolor khi nhan),
     * icon 3D nam truc tiep tren nen man. Chi giu vet nhan: nen bo goc amber nhat. */
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, tile_w, TILE_H_PORT);   /* 4.1.6: ca ngang cung cao 2 dong ten */
    lv_obj_set_style_radius(b, 12, LV_PART_MAIN | LV_STATE_ANY);   /* bo goc 12 px moi trang thai, ca khi nhan (khoi phuc 18/10 10:54) */
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_outline_width(b, 0, LV_PART_MAIN | LV_STATE_ANY);
    lv_obj_set_style_bg_color(b, lv_color_hex(FD_COLOR_PRIMARY), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_set_style_pad_ver(b, 0, 0);   /* bo le doc: icon 48 + 2 dong ten */
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(b, 0, 0);
    lv_obj_t *ic = lv_image_create(b);   /* icon 3D 48x48: 2 + 48 + 2 + nhan Noto 14 vua TILE_H */
    lv_image_set_src(ic, TILES[i].icon);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &fd_font_noto_14, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0x111827), 0);
    lv_obj_set_width(l, lv_pct(100)); lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP); lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);   /* 4.1.6: ca doc lan ngang: xuong dong o khoang trang, toi da 2 dong can giua (khong cat "..." / giua tu) */
    lv_obj_set_style_text_line_space(l, -4, 0);   /* 2 dong ten sat hon */
    lv_label_set_text(l, _(TILES[i].label));
    lv_obj_add_event_cb(b, go_cb, LV_EVENT_CLICKED, (void *)(intptr_t)TILES[i].target);
}

static void grid_resize(int n)
{
    if (!s_grid || n <= 0) return;
    int rows = (n + 2) / 3;
    bool port = lv_display_get_horizontal_resolution(NULL) < lv_display_get_vertical_resolution(NULL);
    int gap = port ? TILE_GAP_ROW_PORT : TILE_GAP_ROW;
    lv_obj_set_size(s_grid, 3 * s_tile_w + 2 * TILE_GAP_COL, rows * TILE_H_PORT + (rows - 1) * gap);
}

static void feat_tiles_build(void)
{
    if (!s_grid) return;
    for (int i = 0; i < FD_FEAT_LIST_MAX; i++) {
        if (s_ft_btn[i]) lv_obj_delete(s_ft_btn[i]);
        s_ft_btn[i] = NULL;
        s_ft_lbl[i] = NULL;
    }
    s_ft_n = fd_feature_list(s_ft, FD_FEAT_LIST_MAX);
    /* 5.7.9: may chu quyet dinh thu tu va an hien. list.json giu nguyen danh sach lan dong bo cuoi (dung ca khi offline).
     * Chi sap xep cuc bo khi chua tung co danh sach tu may chu. */
    if (!fd_feature_has_list() && s_ft_n > 1) qsort(s_ft, (size_t)s_ft_n, sizeof(s_ft[0]), feat_cmp);
    for (int i = 0; i < s_ft_n; i++) {
        lv_obj_t *b = lv_button_create(s_grid);
        lv_obj_remove_style_all(b);
        lv_obj_set_size(b, s_tile_w, TILE_H_PORT);
        lv_obj_set_style_radius(b, 12, LV_PART_MAIN | LV_STATE_ANY);
        lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(FD_COLOR_PRIMARY), LV_STATE_PRESSED);
        lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_STATE_PRESSED);
        lv_obj_set_style_pad_all(b, 2, 0);
        lv_obj_set_style_pad_ver(b, 0, 0);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_style_pad_row(b, 0, 0);
        lv_obj_t *ic = lv_image_create(b);
        lv_image_set_src(ic, feat_icon(s_ft[i].icon));
        lv_obj_set_clickable(ic, false);
        lv_obj_t *l = lv_label_create(b);
        lv_obj_set_style_text_font(l, &fd_font_noto_14, 0);
        lv_obj_set_style_text_color(l, lv_color_hex(0x111827), 0);
        lv_obj_set_width(l, lv_pct(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_line_space(l, -4, 0);
        lv_obj_set_style_max_height(l, 40, 0);
        lv_obj_set_clickable(l, false);
        s_ft_btn[i] = b;
        s_ft_lbl[i] = l;
        feat_paint_one(i);
        lv_obj_add_event_cb(b, feat_click, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_move_to_index(b, FEAT_INSERT + i);
    }
    grid_resize((int)(sizeof(TILES) / sizeof(TILES[0])) + s_ft_n);
}

static void build(lv_obj_t *scr)
{
    fd_feature_load_cache();
    lv_obj_t *body = ui_page_create(scr);
    lv_obj_set_style_pad_row(body, (lv_display_get_horizontal_resolution(NULL) < lv_display_get_vertical_resolution(NULL)) ? 4 : 6, 0);   /* ngang: 28 + 6 + 20 + 6 + 168 = 228 px; doc: khe 4 */
    lv_obj_set_scrollable(body, true);   /* 20/10: Home cuon doc (luoi 3 hang) */
    lv_obj_set_scroll_dir(body, LV_DIR_VER);

    /* Hang tren (theo luong trang, khong co dinh): logo | wifi | pin, can giua */
    lv_obj_t *top = lv_obj_create(body);
    lv_obj_remove_style_all(top);
    lv_obj_set_size(top, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(top, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(top, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(top, 10, 0);
    lv_obj_set_scrollable(top, false);
    lv_obj_set_clickable(top, false);
    lv_obj_t *logo = lv_image_create(top);
    lv_image_set_src(logo, &img_logo);
    s_wifi = lv_label_create(top);
    lv_obj_set_style_text_font(s_wifi, &lv_font_montserrat_14, 0);
    lv_label_set_text(s_wifi, LV_SYMBOL_WIFI);
    lv_obj_set_clickable(s_wifi, true);
    lv_obj_set_ext_click_area(s_wifi, 10);
    lv_obj_add_event_cb(s_wifi, go_cb, LV_EVENT_CLICKED, (void *)(intptr_t)FD_SCR_WIFI);
    s_batt = ui_batt_label_create(top);

    /* Dong trang thai luon hien, can giua ngay duoi hang tren: [chu][👌]. Ca hang (rong 100%) la vung cham + ext 10 px. */
    s_stat = lv_obj_create(body);
    lv_obj_remove_style_all(s_stat);
    lv_obj_set_size(s_stat, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_stat, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s_stat, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(s_stat, 4, 0);
    lv_obj_set_scrollable(s_stat, false);
    lv_obj_set_ext_click_area(s_stat, 10);
    lv_obj_add_event_cb(s_stat, go_cb, LV_EVENT_CLICKED, (void *)(intptr_t)FD_SCR_WIFI);   /* clickable bat/tat trong refresh */
    s_hint = lv_label_create(s_stat);
    lv_label_set_text(s_hint, "");
    if ((lv_display_get_horizontal_resolution(NULL) < lv_display_get_vertical_resolution(NULL))) {   /* doc: 1 dong 20 px (ngan sach 320 px khit), du cat "..." chua anh 16 px + khe 4 */
        lv_obj_set_width(s_hint, lv_display_get_horizontal_resolution(NULL) - 2 * BODY_PAD - 20);
        lv_label_set_long_mode(s_hint, LV_LABEL_LONG_DOT);
    } else {
        lv_label_set_long_mode(s_hint, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_max_width(s_hint, lv_pct(100), 0);
    }
    lv_obj_set_style_text_align(s_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_clickable(s_hint, false);   /* cham roi vao hang cha */
    s_ok = lv_image_create(s_stat);
    lv_image_set_src(s_ok, &img_ok_hand);
    lv_obj_set_clickable(s_ok, false);

    /* Luoi 3x2, kich thuoc px tinh tu do phan giai: khe hang/cot co dinh, can START */
    int32_t gw = lv_display_get_horizontal_resolution(NULL) - 2 * BODY_PAD;
    s_tile_w = (gw - 2 * TILE_GAP_COL) / 3;
    s_grid = lv_obj_create(body);
    lv_obj_remove_style_all(s_grid);
    lv_obj_set_scrollable(s_grid, false);
    lv_obj_set_flex_flow(s_grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_flex_align(s_grid, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_START);
    lv_obj_set_style_pad_row(s_grid, (lv_display_get_horizontal_resolution(NULL) < lv_display_get_vertical_resolution(NULL)) ? TILE_GAP_ROW_PORT : TILE_GAP_ROW, 0);
    lv_obj_set_style_pad_column(s_grid, TILE_GAP_COL, 0);
    for (int i = 0; i < (int)(sizeof(TILES) / sizeof(TILES[0])); i++) tile(s_grid, i, s_tile_w);
    fd_feature_status_t st;
    fd_feature_get(&st);
    s_feat_seen = st.state;
    s_feat_seq = st.list_seq;
    s_feat_toast = false;
    s_feat_net = fd_net_is_connected();
    s_feat_pair = fd_ota_is_paired();
    feat_tiles_build();
    if (!fd_feature_has_list()) kick_sync_if_idle();
    refresh();
}

static void destroy(void)
{
    feat_ovl_close();
    s_stat = s_hint = s_ok = s_wifi = s_batt = s_grid = NULL;
    s_ft_n = 0;
    s_catalog_sync = false;
    s_dl_id[0] = 0;
    memset(s_ft_btn, 0, sizeof(s_ft_btn));
    memset(s_ft_lbl, 0, sizeof(s_ft_lbl));
}
static void on_event(int32_t id, void *data) { (void)id; (void)data; refresh(); }
static void on_tick(void) { refresh(); feature_tick(); }
static bool on_back(void) { if (s_feat_ovl) { feat_ovl_close(); return true; } return false; }

const ui_screen_t g_scr_home = {
    .name = "home", .parent = FD_SCR_HOME, .build = build, .destroy = destroy, .on_event = on_event, .on_tick = on_tick,
    .on_back = on_back,
};
