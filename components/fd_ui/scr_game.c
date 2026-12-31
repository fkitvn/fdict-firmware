/* 4.8.0 Tro choi (Games) - tro choi dau tien: Hung tu (Word catch).
 * Mot the tu (nghia tieng Viet hoac tu tieng Anh) chay ve phia cum nut; hai cong nam sat cum nut, moi cong ghi mot dap an.
 * Chon cong dung truoc khi the cham cong. Dung lien tiep = nhan diem (toi da x5), moi `every` cau dung thi len cap va the
 * chay nhanh hon (ramp_pct), sai hoac de the cham cong = mat 1 mang. Het mang = ket thuc, luu ky luc (NVS).
 *
 * Nut theo goc nhin nguoi dung (ui_btn_user_pos, dung moi huong xoay):
 *   180 do (nut DUOI) the roi xuong, cong trai | phai o day man.   Nut 1 2 = cong trai, Nut 3 4 = cong phai.
 *   0 do   (nut TREN) the bay len,  cong trai | phai o dinh man.   Nut 1 2 = cong trai, Nut 3 4 = cong phai.
 *   90 do  (nut PHAI) the chay sang phai, cong tren | duoi ben phai. Nut 1 2 = cong tren, Nut 3 4 = cong duoi.
 *   270 do (nut TRAI) the chay sang trai, cong tren | duoi ben trai. Nut 1 2 = cong tren, Nut 3 4 = cong duoi.
 *   Cham vao cong cung chon cong do. Giu Nut 1 = quay lai (tam dung + hoi thoat), giu Nut 2 = bang nhanh (tam dung).
 *
 * Tu vung: kho tu da dong bo tren may (fd_sync_build_spell: theo Bo tu dang chon + uu tien hoc, offline 100%),
 * (4.9.4: ca goi tai ve cung vay; truong words cua goi bi bo qua). Khong tai them gi khi choi.
 * 5.5.4: het luot hoac thoat giua chung ghi mot phien hoc (khong cham tung tu), giong Nhai lai.
 * 4.9.6: firmware KHONG con tro choi dung san. Moi tro choi (ca Hung tu, Dung hay Sai) la goi Berry tai tu may chu
 * (web-app server/assets/games/<id>/). 4.9.7: moi game mot slot /data/games/<id>/ (LittleFS), danh sach cache /data/games/list.json
 * hien ngay roi tai ngam; game da cai choi duoc khi offline; nut Dat lai xoa slot + cache + NVS gs/gr; nut Bat dau o cuoi trang.
 * Hoat hinh the (fd.move)
 * va ve van la C: lv_timer 30 ms dong bo bang doi tuong, VM chi chay luat khi co su kien (nut, cham, toi dich, dong ho). */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "fd_assist.h"
#include "fd_audio.h"
#include "fd_berry.h"
#include "fd_display.h"
#include "fd_feature.h"
#include "fd_fonts.h"
#include "fd_game.h"
#include "fd_i18n.h"
#include "fd_net.h"
#include "fd_ota.h"
#include "fd_sync.h"
#include "fd_video.h"
#include "nvs.h"
#include "ui_priv.h"

static const char *TAG = "scr_game";
static char s_open_id[FD_GAME_ID_LEN];

void fd_ui_open_berry(const char *id)
{
    strlcpy(s_open_id, id ? id : "", sizeof(s_open_id));
    fd_ui_show(FD_SCR_GAMES);
}

#define C_OK       0x16A34A
#define C_BAD      0xDC2626
#define C_GATE     0xCBD5E1
#define GM_MAX     200          /* so tu nap cho mot van (xoay vong) */
#define GM_TICK_MS 30           /* ~33 khung/giay */
#define GM_HUD     24
#define GM_LIVES   9
#define OVER_GUARD_MS 900       /* sau khi het van: bo qua nut bam vot trong luc nay */

/* Khoa cu (4.8.0 - 4.9.1), chi doc de chuyen sang luu rieng tung tro choi */
#define K_DIR  "gm_dir"         /* 0 Viet - Anh (the nghia, cong tu), 1 Anh - Viet, 2 Tron */
#define K_SPD  "gm_spd"         /* 0 Cham, 1 Vua, 2 Nhanh */
#define K_REP  "gm_rep"         /* doc tu tieng Anh khi dung */
#define K_BEST "gm_best"        /* ky luc Hung tu dung san */
#define K_PBST "gm_pbest"       /* ky luc goi da cai */
#define K_PID  "gm_pid"         /* id goi cua gm_pbest */
/* 4.9.2 luu rieng tung tro choi (NVS fd): "gs" + fnv1a(id) 8 hex = cai dat, "gr" + 8 hex = bang ky luc top GM_REC_N.
 * id rong = Hung tu dung san. */
#define GM_REC_N 5

typedef struct { uint8_t ver, dir, spd, rep; } gm_set_t;
typedef struct { uint32_t score, when; } gm_rec_t;   /* when = epoch giay, 0 = chua co gio */

/* V_HOME: luoi o tro choi kieu Home. V_MENU: man rieng mot tro choi (Bat dau, Cai dat, Ky luc). */
typedef enum { V_HOME, V_MENU, V_MSG, V_OVER, V_BERRY } view_t;

static view_t s_view;
static lv_obj_t *s_body, *s_dlg;
static uint8_t s_dir, s_spd, s_rep;
static bool s_have_pkg;
static fd_game_cfg_t s_pkg;             /* game dang chon (s_cur) da nap */
static char s_cur[FD_GAME_ID_LEN];      /* 4.9.7: id game dang chon */
static fd_game_cfg_t *s_inst;           /* PSRAM FD_GAME_INST_MAX: moi goi da cai (LittleFS /data/games) */
static int s_ninst;

/* van choi */
static fd_spell_word_t *s_words;        /* PSRAM GM_MAX */
static int s_nw;
static lv_obj_t *s_score_lbl, *s_level_lbl, *s_life[GM_LIVES];
static lv_timer_t *s_timer;
static uint32_t s_over_at;
static int s_score, s_right, s_level, s_best;
static bool s_new_best;
static view_t s_left_from;             /* roi man tu man rieng game (vd mo man Bo tu) -> quay lai dung man do */
static bool s_gate_pair;                /* 4.9.0: chua dang nhap -> cong Dang nhap chung (nhu cac mo-dun hoc) */

/* 4.9.0 tro choi Berry (goi type berry) */
static bool s_berry_on;
/* 5.7.6 FDict AI (goi direct): tu nghi nhu man tro ly cu. ~90 s khong cham / bam / noi, hoac man hinh da tat -> dong phien AI.
 * Sau do khong tu ket noi lai cho toi khi nguoi dung cham / bam (chan script tu mo lai phien luc dang nghi). */
#define AI_PARK_MS 90000
static uint32_t s_ai_act_tick;          /* lan cham / bam cuoi tren man Berry */
static int64_t s_ai_talk_seen;         /* fd_assist_talk_ms() lan kiem tra truoc */
static uint32_t s_ai_talk_tick;        /* luc thay moc hoi thoai doi */
static bool s_ai_parked;
static bool s_sess_open;
static char s_sess_mod[FD_FEAT_ID_LEN];
/* 5.7.4: phien tu dong cho moi tinh nang (mo den khi thoat). Script tu mo phien (tro choi) thi bo phien tu dong. */
#define AUTO_SESS_MIN_MS 10000
static bool s_auto_sess;
static uint32_t s_auto_t0;
static char s_auto_id[FD_FEAT_ID_LEN];
static fd_berry_word_t *s_bwords;       /* tro vao s_words, giu den khi VM dung */
static lv_obj_t *s_bplay, *s_bo[FD_BERRY_OBJ_MAX], *s_bl[FD_BERRY_OBJ_MAX], *s_bs[FD_BERRY_OBJ_MAX];
/* dung chung g_ui_berry_cur / g_ui_berry_tmp trong ui_widgets.c (PSRAM) */
/* 5.1.0 fd.deco (vet sang, day, nut) va hat fd.burst */
static lv_obj_t *s_bdeco[FD_BERRY_OBJ_MAX][3];
static lv_obj_t *s_bpie[FD_BERRY_OBJ_MAX];   /* 5.6.1 fd.pie */
#define PART_N 32
typedef struct { lv_obj_t *o; float x, y, vx, vy; int16_t life, ttl; } part_t;
static part_t s_part[PART_N];
static lv_obj_t *s_bfx;   /* lop hat, nam tren s_bplay */
static lv_obj_t *s_bqr, *s_bqr_wrap;
/* 5.7.8 lop video (fd_video, goi Word Hunt): lv_image 320x180 nam ngay duoi s_bplay, chi tao khi co khung dau tien */
static lv_obj_t *s_vimg;
static lv_image_dsc_t s_vdsc;
static uint32_t s_vseq;
static bool s_vpaused_ui;   /* video bi tam dung vi hop thoai / bang nhanh: tu phat tiep khi dong */
static char s_bqr_url[96];
static int s_blives_max;

/* luoi tro choi (V_HOME) */
static lv_obj_t *s_on_status, *s_grid, *s_dl_lbl, *s_list_spin, *s_load_ovl, *s_load_lbl;
static lv_timer_t *s_on_timer;
static fd_game_entry_t *s_entries;      /* PSRAM FD_GAME_LIST_MAX, ban sao danh sach may chu */
static int s_nentries;
static char s_dl_id[FD_GAME_ID_LEN];   /* game dang tai (rong = khong) */
static char s_dl_fail_id[FD_GAME_ID_LEN];
static uint32_t s_list_seq;
static fd_game_state_t s_on_seen;
static bool s_on_net;
static bool s_on_pair;

LV_IMAGE_DECLARE(img_game_basket);
LV_IMAGE_DECLARE(img_game_paw);
LV_IMAGE_DECLARE(img_game_check);
LV_IMAGE_DECLARE(img_game_joystick);
LV_IMAGE_DECLARE(img_game_zap);
LV_IMAGE_DECLARE(img_game_clock);
LV_IMAGE_DECLARE(img_game_video);
LV_IMAGE_DECLARE(img_game_heart);
LV_IMAGE_DECLARE(img_trophy);   /* 4.9.8 the ky luc */

static void show_menu(void);
static void show_plain_setup(void);
static void go_menu_async(void *a);
static void go_home_async(void *a);
static void show_home(void);
static void show_over(void);
static void show_berry(void);

static void *ps_alloc(size_t n)
{
    void *p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : calloc(1, n);
}

/* ---------- NVS: cai dat + ky luc rieng tung tro choi ---------- */
static uint8_t nv_u8(nvs_handle_t h, const char *k, uint8_t def, uint8_t max)
{
    uint8_t v = def;
    nvs_get_u8(h, k, &v);
    return v <= max ? v : def;
}

static bool use_pkg(void) { return s_have_pkg; }
static void select_game(const char *id)
{
    strlcpy(s_cur, id ? id : "", sizeof(s_cur));
    s_have_pkg = s_cur[0] && fd_game_load(s_cur, &s_pkg);
}
static const char *cur_id(void) { return use_pkg() ? s_pkg.id : ""; }
/* 4.9.6: goi "catch" (Hung tu) thua ke cai dat + ky luc cua Hung tu dung san cu (id rong) */
static const char *legacy_id(void) { return use_pkg() && !strcmp(s_pkg.id, "catch") ? "" : NULL; }

static void gm_key(char out[12], char kind, const char *id)
{
    uint32_t h = 2166136261u;
    for (const char *p = id; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    snprintf(out, 12, "g%c%08lx", kind, (unsigned long)h);
}

/* Cai dat tro choi dang chon -> s_dir, s_spd, s_rep. Lan dau: lay khoa cu (gm_dir...) cho moi tro choi. */
static void set_load(void)
{
    s_dir = 0; s_spd = 1; s_rep = 0;
    if (s_have_pkg && s_pkg.plain) { s_spd = 0; s_rep = 15; }
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READONLY, &h) != ESP_OK) return;
    char k[12];
    gm_key(k, 's', cur_id());
    gm_set_t g;
    size_t n = sizeof(g);
    bool ok = nvs_get_blob(h, k, &g, &n) == ESP_OK && n == sizeof(g);
    if (!ok && legacy_id()) {
        gm_key(k, 's', legacy_id());
        n = sizeof(g);
        ok = nvs_get_blob(h, k, &g, &n) == ESP_OK && n == sizeof(g);
    }
    if (s_have_pkg && s_pkg.plain) {
        s_dir = 0;
        s_spd = 0;
        s_rep = 0;
        if (ok) {
            s_dir = g.dir <= 1 ? g.dir : 0;
            s_spd = g.spd <= 1 ? g.spd : 0;
            s_rep = (g.rep >= 1 && g.rep <= 180) ? g.rep : 15;
        } else s_rep = 15;
        nvs_close(h);
        return;
    }
    if (ok) {
        s_dir = g.dir <= 2 ? g.dir : 0;
        s_spd = g.spd <= 2 ? g.spd : 1;
        s_rep = g.rep ? 1 : 0;
    } else {
        s_dir = nv_u8(h, K_DIR, 0, 2);
        s_spd = nv_u8(h, K_SPD, 1, 2);
        s_rep = nv_u8(h, K_REP, 0, 1);
    }
    nvs_close(h);
}

static void set_save(void)
{
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READWRITE, &h) != ESP_OK) return;
    char k[12];
    gm_key(k, 's', cur_id());
    gm_set_t g = {1, s_dir, s_spd, s_rep};
    nvs_set_blob(h, k, &g, sizeof(g));
    nvs_commit(h);
    nvs_close(h);
}

/* Bang ky luc (giam dan). Tra so muc. Lan dau: lay ky luc cu (gm_best / gm_pbest) lam muc dau (khong co ngay). */
static int rec_load(gm_rec_t out[GM_REC_N])
{
    memset(out, 0, sizeof(gm_rec_t) * GM_REC_N);
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READONLY, &h) != ESP_OK) return 0;
    char k[12];
    gm_key(k, 'r', cur_id());
    size_t n = sizeof(gm_rec_t) * GM_REC_N;
    bool ok = nvs_get_blob(h, k, out, &n) == ESP_OK && n == sizeof(gm_rec_t) * GM_REC_N;
    if (!ok && legacy_id()) {
        gm_key(k, 'r', legacy_id());
        n = sizeof(gm_rec_t) * GM_REC_N;
        ok = nvs_get_blob(h, k, out, &n) == ESP_OK && n == sizeof(gm_rec_t) * GM_REC_N;
    }
    if (!ok) {
        memset(out, 0, sizeof(gm_rec_t) * GM_REC_N);
        uint32_t v = 0;
        if (use_pkg() && !legacy_id()) {
            char id[FD_GAME_ID_LEN] = "";
            size_t m = sizeof(id);
            if (nvs_get_str(h, K_PID, id, &m) == ESP_OK && !strcmp(id, s_pkg.id)) nvs_get_u32(h, K_PBST, &v);
        } else {
            nvs_get_u32(h, K_BEST, &v);
        }
        out[0].score = v;
    }
    nvs_close(h);
    int c = 0;
    while (c < GM_REC_N && out[c].score > 0) c++;
    return c;
}

static int best_load(void)
{
    gm_rec_t r[GM_REC_N];
    return rec_load(r) > 0 ? (int)r[0].score : 0;
}

/* Them diem vao bang (neu lot top). */
static void rec_add(int score)
{
    if (score <= 0) return;
    gm_rec_t r[GM_REC_N];
    rec_load(r);
    int pos = GM_REC_N;
    for (int i = 0; i < GM_REC_N; i++) if ((uint32_t)score > r[i].score) { pos = i; break; }
    if (pos >= GM_REC_N) return;
    memmove(&r[pos + 1], &r[pos], sizeof(gm_rec_t) * (GM_REC_N - 1 - pos));
    time_t now = time(NULL);
    r[pos].score = (uint32_t)score;
    r[pos].when = now > 1700000000 ? (uint32_t)now : 0;   /* chua co gio SNTP -> khong ghi ngay */
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READWRITE, &h) != ESP_OK) return;
    char k[12];
    gm_key(k, 'r', cur_id());
    nvs_set_blob(h, k, r, sizeof(r));
    nvs_commit(h);
    nvs_close(h);
}

/* Icon o: truong "icon" cua goi, khong co thi can dieu khien. */
static const lv_image_dsc_t *game_icon(const char *icon)
{
    if (icon && !strcmp(icon, "paw")) return &img_game_paw;
    if (icon && !strcmp(icon, "check")) return &img_game_check;
    if (icon && !strcmp(icon, "basket")) return &img_game_basket;
    if (icon && !strcmp(icon, "joystick")) return &img_game_joystick;
    if (icon && !strcmp(icon, "zap")) return &img_game_zap;
    if (icon && !strcmp(icon, "clock")) return &img_game_clock;
    if (icon && !strcmp(icon, "video")) return &img_game_video;
    if (icon && !strcmp(icon, "heart")) return &img_game_heart;
    return &img_game_joystick;
}

/* 4.9.3 so sanh phien ban goi: tung phan cach dau cham, so truoc (1.10 > 1.9), phan chu con lai so theo strcmp. */
static int ver_cmp(const char *a, const char *b)
{
    while (*a || *b) {
        unsigned long na = 0, nb = 0;
        bool da = false, db = false;
        while (*a >= '0' && *a <= '9') { na = na * 10 + (unsigned long)(*a++ - '0'); da = true; }
        while (*b >= '0' && *b <= '9') { nb = nb * 10 + (unsigned long)(*b++ - '0'); db = true; }
        if (da != db) return da ? 1 : -1;   /* co so > khong co (1.0 > 1.) */
        if (na != nb) return na > nb ? 1 : -1;
        const char *ea = a, *eb = b;
        while (*ea && *ea != '.') ea++;
        while (*eb && *eb != '.') eb++;
        size_t la = (size_t)(ea - a), lb = (size_t)(eb - b);
        int c = strncmp(a, b, la < lb ? la : lb);
        if (c) return c > 0 ? 1 : -1;
        if (la != lb) return la < lb ? 1 : -1;   /* 1.0.0 > 1.0.0-beta */
        a = ea; b = eb;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

/* Trang thai goi so voi danh sach may chu: G_NONE chua cai, G_OK da cai ban moi nhat (hoac moi hon), G_OLD da cai ban cu.
 * Chua co danh sach (khong mang) thi khong biet ban moi -> goi dang cai van choi duoc. */
typedef enum { G_NONE, G_OK, G_OLD } gstate_t;
static int inst_find(const char *id)
{
    for (int i = 0; s_inst && i < s_ninst; i++) if (!strcmp(s_inst[i].id, id)) return i;
    return -1;
}

static void inst_reload(void)
{
    if (!s_inst) s_inst = ps_alloc(sizeof(fd_game_cfg_t) * FD_GAME_INST_MAX);
    s_ninst = s_inst ? fd_game_installed_list(s_inst, FD_GAME_INST_MAX) : 0;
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

/* 5.4.9: so ban da cai voi danh sach da luu tren may */
static gstate_t entry_state(const fd_game_entry_t *g)
{
    int i = inst_find(g->id);
    if (i < 0) return G_NONE;
    if (s_inst[i].broken) return strcmp(s_inst[i].version, g->version) != 0 ? G_OLD : G_OK;
    return ver_cmp(s_inst[i].version, g->version) >= 0 ? G_OK : G_OLD;
}

/* ---------- widget nho ---------- */
static lv_obj_t *label(lv_obj_t *p, const char *t, const lv_font_t *f, uint32_t col)
{
    lv_obj_t *l = ui_label_create(p, t, f, col);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    return l;
}

static lv_obj_t *row(lv_obj_t *p)
{
    lv_obj_t *r = lv_obj_create(p);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 8, 0);
    lv_obj_set_scrollable(r, false);
    return r;
}

static void timers_stop(void)
{
    if (s_timer) { lv_timer_delete(s_timer); s_timer = NULL; }
    if (s_on_timer) { lv_timer_delete(s_on_timer); s_on_timer = NULL; }
}

static bool play_kind(const char *k)
{
    return k && (!strcmp(k, "balloon-pop") || !strcmp(k, "catch") || !strcmp(k, "true-false"));
}

static void del_berry_async(void *a);

static void berry_cmd(const fd_berry_cmd_t *c)
{
    switch (c->type) {
    case FD_BERRY_CMD_SESS_BEGIN:
        if (!play_kind(c->arg) && strcmp(c->arg, s_cur)) break;
        s_auto_sess = false;
        fd_sync_session_begin(c->arg);
        strlcpy(s_sess_mod, c->arg, sizeof(s_sess_mod));
        s_sess_open = true;
        break;
    case FD_BERRY_CMD_EVENT:
        if (play_kind(c->arg) || !strcmp(c->arg, s_cur)) fd_sync_event_session(c->arg);
        break;
    case FD_BERRY_CMD_SESS_END:
        fd_sync_session_end();
        s_sess_open = false;
        break;
    case FD_BERRY_CMD_LEAVE:
        if (s_pkg.direct) lv_async_call(go_home_async, NULL);
        else if (s_pkg.plain) lv_async_call(go_menu_async, NULL);
        break;
    case FD_BERRY_CMD_DECK:     /* 5.7.8 fd.deck_open(): man Bo tu dung chung; quay lai thi mo lai tinh nang, nap lai tu */
        fd_ui_show(FD_SCR_DECK);
        break;
    case FD_BERRY_CMD_RESULT: { /* 5.7.8 fd.result(i, dung): ghi ket qua hoc cua tu nhu Luyen tap (k quiz) */
        int i = -1, ok = 0;
        if (sscanf(c->arg, "%d:%d", &i, &ok) == 2 && i >= 0 && i < s_nw && s_words) fd_sync_event("quiz", s_words[i].wid, ok != 0);
        break;
    }
    case FD_BERRY_CMD_REMOVE:   /* fd.remove(): thung rac trong script (tro ly...) -> hop thoai xoa nhu Bam gio */
        lv_async_call(del_berry_async, NULL);
        break;
    default:
        break;
    }
}

static void berry_drain(void)
{
    fd_berry_cmd_t c;
    while (fd_berry_cmd_take(&c)) berry_cmd(&c);
}

/* Ghi phien dang mo (script tu mo hoac phien tu dong) vao outbox roi dong. Goi khi thoat tinh nang, hoac ngay truoc deep sleep. */
static void sess_flush(void)
{
    if (s_sess_open && s_sess_mod[0]) {
        fd_sync_event_session(s_sess_mod);
        fd_sync_session_end();
    }
    s_sess_open = false;
    if (s_auto_sess) {   /* ghi 1 phien = thoi gian mo tinh nang, bo qua lan mo qua ngan */
        s_auto_sess = false;
        if (lv_tick_elaps(s_auto_t0) >= AUTO_SESS_MIN_MS) fd_sync_event_session(s_auto_id);
        fd_sync_session_end();
    }
}

void fd_ui_game_flush_session(void)
{
    if (s_berry_on) sess_flush();
}

/* 5.7.8: an lop video roi dung fd_video + giai phong bo dem (.fdv, khung). Goi truoc khi xoa s_body / s_bplay. */
static void video_teardown(void)
{
    if (s_vimg) {
        lv_obj_delete(s_vimg);
        s_vimg = NULL;
    }
    s_vseq = 0;
    s_vpaused_ui = false;
    fd_video_release();
}

static void berry_stop(void)
{
    video_teardown();
    if (s_berry_on) {
        berry_drain();
        sess_flush();
        fd_berry_stop();
        s_berry_on = false;
        fd_assist_disconnect();
        fd_assist_prefs_flush();
    }
    free(s_bwords);
    s_bwords = NULL;
    s_bplay = NULL;
    s_bfx = NULL;
    s_bqr = NULL;
    s_bqr_wrap = NULL;
    s_bqr_url[0] = 0;
    memset(s_part, 0, sizeof(s_part));
    memset(s_bdeco, 0, sizeof(s_bdeco));
    memset(s_bpie, 0, sizeof(s_bpie));
    memset(s_bo, 0, sizeof(s_bo));
    memset(s_bl, 0, sizeof(s_bl));
    memset(s_bs, 0, sizeof(s_bs));
}

static void body_reset(void)
{
    timers_stop();
    berry_stop();
    lv_obj_clean(s_body);
    s_score_lbl = s_level_lbl = s_on_status = s_grid = s_dl_lbl = s_list_spin = NULL;
    memset(s_life, 0, sizeof(s_life));
    lv_obj_set_style_pad_all(s_body, 6, 0);
    lv_obj_set_style_pad_row(s_body, 6, 0);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(s_body, false);
}

static void dlg_close(void)
{
    ui_dialog_close(&s_dlg);
}

/* ---------- MAN RIENG MOT TRO CHOI (4.9.4: mot trang cuon) ----------
 * Tieu de, ky luc, Cai dat (Bo tu, chieu, toc do, doc tu), nut Bat dau. Khong hien gioi thieu hay phien ban.
 * Doi tuy chon: luu NVS roi dung lai trang va giu vi tri cuon. */
static lv_obj_t *s_menu_sc;
static int32_t s_menu_y;                /* vi tri cuon can khoi phuc sau khi dung lai */
static void start(void);
static void go_menu_async(void *a) { (void)a; if (s_body) { if (s_pkg.direct) { show_home(); return; } s_menu_y = 0; if (s_pkg.plain) show_plain_setup(); else show_menu(); } }   /* 5.8.1: goi direct khong co man thiet lap mac dinh, ve Home */
static void go_home_async(void *a) { (void)a; show_home(); }
static void menu_keep_async(void *a)
{
    (void)a;
    if (!s_body || s_view != V_MENU) return;
    if (s_pkg.direct) { show_home(); return; }   /* 5.8.1 */
    s_menu_y = s_menu_sc ? lv_obj_get_scroll_y(s_menu_sc) : 0;
    if (s_pkg.plain) show_plain_setup();
    else show_menu();
}
enum { OPT_DIR, OPT_SPD, OPT_REP, OPT_MINS };
static lv_obj_t *s_min_lbl, *s_min_slider;

static void opt_cb(lv_event_t *e)
{
    intptr_t ud = (intptr_t)lv_event_get_user_data(e);
    int grp = (int)(ud >> 4), v = (int)(ud & 0xF);
    if (grp == OPT_DIR) s_dir = (uint8_t)(v <= 2 ? v : 0);
    else if (grp == OPT_SPD) s_spd = (uint8_t)(v <= 2 ? v : 1);
    else if (grp == OPT_REP) s_rep = v ? 1 : 0;
    else if (grp == OPT_MINS) {
        static const uint8_t MINS[] = {5, 15, 30, 60};
        s_rep = MINS[v < 4 ? v : 0];
    }
    set_save();
    lv_async_call(menu_keep_async, NULL);
}

static int mins_sel(void)
{
    static const int MINS[] = {5, 15, 30, 60};
    for (int i = 0; i < 4; i++) if (s_rep == MINS[i]) return i;
    return -1;
}

static void mins_slider_cb(lv_event_t *e)
{
    int v = s_min_slider ? (int)lv_slider_get_value(s_min_slider) : (int)s_rep;
    if (v < 1) v = 1;
    if (v > 180) v = 180;
    s_rep = (uint8_t)v;
    if (s_min_lbl) lv_label_set_text_fmt(s_min_lbl, "%u %s", (unsigned)s_rep, _("TIMER_MIN"));
    if (lv_event_get_code(e) != LV_EVENT_RELEASED) return;
    set_save();
    lv_async_call(menu_keep_async, NULL);
}

static void start_async(void *a) { (void)a; if (s_body && (s_view == V_MENU || s_view == V_OVER || s_view == V_MSG || s_view == V_HOME)) start(); }
static void begin_cb(lv_event_t *e) { (void)e; lv_async_call(start_async, NULL); }

static const char *cur_name(void) { return fd_i18n_feat_loc(s_pkg.id, s_pkg.name_l, s_pkg.name); }

/* 4.9.5: tuy chon Chieu / Toc do hien khi tro choi dung den (Hung tu dung san, goi catch; goi Berry neu script
 * goi fd.opt("dir") / fd.opt("spd")). */
static void cur_opts(bool *dir, bool *spd)
{
    size_t len = 0;
    char *sc = fd_game_script(s_cur, &len);
    *dir = sc && strstr(sc, "fd.opt(\"dir\")");
    *spd = sc && strstr(sc, "fd.opt(\"spd\")");
    free(sc);
}

static void del_cb(lv_event_t *e);

static void plain_bg(bool dark)
{
    if (!s_body) return;
    lv_obj_t *scr = lv_obj_get_screen(s_body);
    lv_obj_set_style_bg_color(scr, lv_color_hex(dark ? 0x111827 : 0xF4F6F8), 0);
}

/* Moi feature: tieu de + thung rac ben phai. Noi dung cuon. Nut Bat dau ghim day man. */
static lv_obj_t *feat_setup_begin(const char *title)
{
    lv_obj_set_scrollable(s_body, false);
    lv_obj_set_flex_flow(s_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_body, 4, 0);
    lv_obj_t *sc = lv_obj_create(s_body);
    lv_obj_remove_style_all(sc);
    lv_obj_set_width(sc, lv_pct(100));
    lv_obj_set_flex_grow(sc, 1);
    lv_obj_set_flex_flow(sc, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(sc, 6, 0);
    lv_obj_set_style_pad_bottom(sc, 4, 0);
    lv_obj_set_scroll_dir(sc, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(sc, LV_SCROLLBAR_MODE_AUTO);
    lv_obj_t *hr = row(sc);
    lv_obj_set_height(hr, 32);
    lv_obj_set_flex_align(hr, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_t *t = ui_label_create(hr, title ? title : "", &fd_font_noto_18, FD_COLOR_PRIMARY_TEXT);
    lv_obj_set_flex_grow(t, 1);
    lv_label_set_long_mode(t, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_t *b = lv_button_create(hr);
    lv_obj_set_size(b, 32, 32);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_color(b, lv_color_white(), 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(b, 1, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(C_BAD), 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(C_BAD), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_10, LV_STATE_PRESSED);
    lv_obj_t *ic = ui_label_create(b, LV_SYMBOL_TRASH, &fd_font_noto_14, C_BAD);
    lv_obj_center(ic);
    lv_obj_add_event_cb(b, del_cb, LV_EVENT_CLICKED, NULL);
    return sc;
}

static void show_plain_setup(void)
{
    s_view = V_MENU;
    dlg_close();
    berry_stop();
    body_reset();
    plain_bg(false);
    select_game(s_cur);
    if (!s_have_pkg) { show_home(); return; }
    set_load();
    lv_obj_t *sc = feat_setup_begin(cur_name());
    s_menu_sc = sc;
    static const char *const MINS[] = {"5", "15", "30", "60"};
    static const char *const COL[] = {"TIMER_LIGHT", "TIMER_DARK"};
    static const char *const FACE[] = {"TIMER_DIGITS", "TIMER_TEXT"};
    ui_setup_opt_row(sc, _("TIMER_TIME"), MINS, 4, mins_sel(), opt_cb, OPT_MINS, UI_OPT_WIDE);
    lv_obj_t *mr = row(sc);
    s_min_lbl = ui_label_create(mr, "", &fd_font_noto_14, FD_COLOR_TEXT);
    lv_obj_set_width(s_min_lbl, 78);
    lv_label_set_text_fmt(s_min_lbl, "%u %s", (unsigned)s_rep, _("TIMER_MIN"));
    s_min_slider = lv_slider_create(mr);
    lv_obj_set_flex_grow(s_min_slider, 1);
    lv_obj_set_height(s_min_slider, 12);
    lv_obj_set_ext_click_area(s_min_slider, 16);
    lv_slider_set_range(s_min_slider, 1, 180);
    lv_slider_set_value(s_min_slider, s_rep, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(s_min_slider, lv_color_hex(FD_COLOR_PRIMARY), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(s_min_slider, lv_color_hex(FD_COLOR_PRIMARY), LV_PART_KNOB);
    lv_obj_add_event_cb(s_min_slider, mins_slider_cb, LV_EVENT_VALUE_CHANGED, NULL);
    lv_obj_add_event_cb(s_min_slider, mins_slider_cb, LV_EVENT_RELEASED, NULL);
    ui_setup_opt_row(sc, _("TIMER_COLOR"), COL, 2, s_dir, opt_cb, OPT_DIR, UI_OPT_WIDE);
    ui_setup_opt_row(sc, _("TIMER_FACE"), FACE, 2, s_spd, opt_cb, OPT_SPD, UI_OPT_WIDE);
    ui_setup_start(s_body, begin_cb);
}

static void show_menu(void)
{
    s_view = V_MENU;
    dlg_close();
    body_reset();
    select_game(s_cur);
    if (!s_have_pkg) { show_home(); return; }
    set_load();
    lv_obj_t *sc = feat_setup_begin(cur_name());
    s_menu_sc = sc;
    bool o_dir, o_spd;
    cur_opts(&o_dir, &o_spd);
    char tmp[96];

    /* 4.9.8: ky luc = the nho (cup + diem cao nhat) ngay truoc Cai dat; chi diem cao nhat, khong bang top 5 */
    {
        int best = best_load();
        lv_obj_t *cd = lv_obj_create(sc);
        lv_obj_set_scrollable(cd, false);
        lv_obj_set_clickable(cd, false);
        lv_obj_set_size(cd, LV_PCT(100), LV_SIZE_CONTENT);
        lv_obj_set_style_bg_color(cd, lv_color_hex(FD_COLOR_PRIMARY_TINT), 0);
        lv_obj_set_style_bg_opa(cd, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(cd, lv_color_hex(FD_COLOR_PRIMARY), 0);
        lv_obj_set_style_border_width(cd, 1, 0);
        lv_obj_set_style_radius(cd, 12, 0);
        lv_obj_set_style_pad_hor(cd, 10, 0);
        lv_obj_set_style_pad_ver(cd, 6, 0);
        lv_obj_set_style_pad_column(cd, 8, 0);
        lv_obj_set_style_margin_top(cd, 6, 0);
        lv_obj_set_flex_flow(cd, LV_FLEX_FLOW_ROW);
        lv_obj_set_flex_align(cd, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_t *ti = lv_image_create(cd);
        lv_image_set_src(ti, &img_trophy);
        lv_obj_t *kl = ui_label_create(cd, _("GAME_RECORDS"), &fd_font_noto_18, FD_COLOR_PRIMARY_TEXT);
        lv_obj_set_flex_grow(kl, 1);
        if (best > 0) {
            snprintf(tmp, sizeof(tmp), "%d", best);
            ui_label_create(cd, tmp, &fd_font_mont_24, FD_COLOR_ON_PRIMARY);
        } else {
            ui_label_create(cd, _("GAME_NO_RECORDS"), &fd_font_noto_14, FD_COLOR_TEXT_MUTED);
        }
    }

    const char *DIR[3];
    DIR[0] = fd_sync_target_is_fr() ? "SPELL_BUILD_FR" : "SPELL_BUILD_EN";
    DIR[1] = "SPELL_BUILD_VI";
    DIR[2] = "SPELL_DIR_MIX";
    static const char *const SPD[] = {"GAME_SLOW", "GAME_NORMAL", "GAME_FAST"};
    static const char *const RP[] = {"OFF", "ON"};
    ui_setup_deck(sc, menu_keep_async);   /* 4.9.4: moi tro choi dung Bo tu cua may (chung voi cac muc hoc) */
    if (o_dir) ui_setup_opt_row(sc, _("SEN_DIR"), DIR, 3, s_dir, opt_cb, OPT_DIR, UI_OPT_WRAP);
    if (o_spd) ui_setup_opt_row(sc, _("GAME_SPEED"), SPD, 3, s_spd, opt_cb, OPT_SPD, 0);
    ui_setup_opt_row(sc, _("AUTO_PLAY"), RP, 2, s_rep, opt_cb, OPT_REP, UI_OPT_WIDE);

    ui_setup_start(s_body, begin_cb);
    if (s_menu_y > 0) {
        lv_obj_update_layout(sc);
        lv_obj_scroll_to_y(sc, s_menu_y, LV_ANIM_OFF);
    }
    s_menu_y = 0;
}

static void msg_back_cb(lv_event_t *e) { (void)e; lv_async_call(go_menu_async, NULL); }

static void show_msg(const char *msg, const char *hint)
{
    s_view = V_MSG;
    body_reset();
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(s_body, msg, &fd_font_noto_18, FD_COLOR_TEXT);
    if (hint) label(s_body, hint, &fd_font_noto_14, FD_COLOR_TEXT_MUTED);
    lv_obj_t *r = row(s_body);
    ui_gate_btn(r, _("BACK"), false, msg_back_cb);
    s_view = V_MSG;
}

/* nap tu cho van moi: goi da cai (neu co tu) hoac kho tu dong bo. Chi giu tu co du en + vi. */
static int load_words(void)
{
    if (!s_words) s_words = ps_alloc(GM_MAX * sizeof(fd_spell_word_t));
    if (!s_words) return -1;
    /* 4.9.4: moi tro choi (dung san, goi catch, goi Berry) lay tu kho tu da dong bo theo Bo tu dang chon;
     * truong words trong goi (neu co) bi bo qua - goi chi mang luat, thong so, giao dien. */
    int got = fd_sync_build_spell(s_words, GM_MAX);
    int n = 0;
    for (int i = 0; i < got; i++) {
        if (!s_words[i].en[0] || !s_words[i].vi[0]) continue;
        if (n != i) s_words[n] = s_words[i];
        n++;
    }
    return n;
}

static void load_ovl_open(const char *txt);
static void dl_begin(const fd_game_entry_t *g, lv_obj_t *tile_btn);
static void start(void)
{
    dlg_close();
    select_game(s_cur);
    if (!s_have_pkg) { show_home(); return; }
    if (!s_pkg.runnable) {   /* goi can firmware moi hon ban dang chay */
        char t[64];
        snprintf(t, sizeof(t), _("GAME_NEED_FW"), s_pkg.min_fw[0] ? s_pkg.min_fw : "?");
        fd_ui_toast(t);
        show_home();
        return;
    }
    if (s_pkg.direct && s_pkg.words) {   /* 5.7.8: mo thang script nhung van nap tu Bo tu dang chon; thieu tu -> script bao */
        s_nw = 0;
        if (fd_sync_ready() && fd_sync_pick_count(0) > 0) {
            int n = load_words();
            if (n > 0) s_nw = n;
        }
        show_berry();
        return;
    }
    if (s_pkg.plain || s_pkg.direct) {
        s_nw = 0;
        if (s_pkg.plain) set_load();
        show_berry();
        return;
    }
    set_load();
    if (!fd_sync_ready()) {
        bool paired = fd_ota_is_paired();
        show_msg(paired ? _("NO_OFFLINE_DATA_YET") : _("PAIR_TO_STUDY"), paired ? _("SYNC_AUTO_HINT") : _("PAIR_HINT"));
        return;
    }
    if (fd_sync_pick_count(0) <= 0) { fd_ui_toast(_("NO_DECK_WORDS")); show_menu(); return; }
    int n = load_words();
    if (n < 0) { show_msg(_("MEMORY_ERROR"), NULL); return; }
    if (n < 4) { show_msg(_("GAME_FEW_WORDS"), _("GAME_FEW_WORDS_HINT")); return; }   /* bo tu qua it tu */
    s_nw = n;
    s_best = best_load();
    s_new_best = false;
    show_berry();   /* 4.9.5: moi tro choi (dung san, goi catch, goi Berry) */
}

/* ---------- CHOI (4.9.5: moi tro choi la script Berry) ---------- */
/* HUD: diem (trai), cap (giua), mang (phai) */
static void mk_hud(int32_t y, int32_t w)
{
    lv_obj_t *hud = lv_obj_create(s_body);
    lv_obj_remove_style_all(hud);
    lv_obj_set_pos(hud, 0, y);
    lv_obj_set_size(hud, w, GM_HUD);
    lv_obj_set_style_pad_hor(hud, 6, 0);
    lv_obj_set_flex_flow(hud, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(hud, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_scrollable(hud, false);
    lv_obj_set_clickable(hud, false);
    s_score_lbl = ui_label_create(hud, "", &fd_font_noto_14, FD_COLOR_TEXT);
    s_level_lbl = ui_label_create(hud, "", &fd_font_noto_14, FD_COLOR_PRIMARY_TEXT);
    lv_obj_t *lv = lv_obj_create(hud);
    lv_obj_remove_style_all(lv);
    lv_obj_set_size(lv, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(lv, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(lv, 4, 0);
    lv_obj_set_clickable(lv, false);
    for (int i = 0; i < GM_LIVES; i++) {
        lv_obj_t *d = lv_obj_create(lv);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_clickable(d, false);
        lv_obj_set_hidden(d, true);
        s_life[i] = d;
    }
}

static bool paused(void) { return s_dlg != NULL || ui_quick_is_open(); }

/* ---------- TRO CHOI BERRY (4.9.0) ---------- */
static void btap_cb(lv_event_t *e)
{
    if (s_view != V_BERRY || paused()) return;
    s_ai_act_tick = lv_tick_get();
    s_ai_parked = false;   /* 5.7.6: cham nhanh (<30ms) van go trang thai nghi */
    fd_berry_event(FD_BERRY_EV_TAP, (int)(intptr_t)lv_event_get_user_data(e));
}

static void bdrag_cb(lv_event_t *e)
{
    if (s_view != V_BERRY || paused()) return;
    s_ai_act_tick = lv_tick_get();
    s_ai_parked = false;   /* 5.7.6 */
    lv_obj_t *b = lv_event_get_target(e);
    lv_obj_t *par = lv_obj_get_parent(b);
    lv_indev_t *in = lv_indev_active();
    if (!par || !in) return;
    lv_point_t p;
    lv_area_t a;
    lv_indev_get_point(in, &p);
    lv_obj_get_coords(par, &a);
    fd_berry_drag((int)(intptr_t)lv_event_get_user_data(e), (int)(p.x - a.x1));
}

static void berry_hud(const fd_berry_misc_t *m)
{
    char t[48];
    if (s_score_lbl) {
        char s[64];
        snprintf(s, sizeof(s), _("GAME_SCORE_N"), m->score);
        if (m->combo >= 2) {
            snprintf(t, sizeof(t), "  x%d", m->combo);
            strlcat(s, t, sizeof(s));
        }
        lv_label_set_text(s_score_lbl, s);
    }
    if (s_level_lbl) {
        if (m->level > 0) snprintf(t, sizeof(t), _("GAME_LEVEL_N"), m->level);
        else t[0] = 0;
        lv_label_set_text(s_level_lbl, t);
    }
    for (int i = 0; i < GM_LIVES; i++) {
        if (!s_life[i]) continue;
        lv_obj_set_hidden(s_life[i], m->lives < 0 || i >= s_blives_max);
        lv_obj_set_style_bg_color(s_life[i], lv_color_hex(i < m->lives ? C_BAD : C_GATE), 0);
    }
}

static const lv_font_t *bfont(uint8_t f)
{
    return f >= 32 ? &fd_font_mont_32 : f >= 18 ? &fd_font_noto_18 : f >= 14 ? &fd_font_noto_14 : &fd_font_noto_12;
}

/* 5.1.0 fd.deco: 1 vet sang (elip trang mo goc tren trai), 2 day treo, 4 nut that (mau nen) duoi doi tuong */
static void berry_deco(int i, const fd_berry_obj_t *o)
{
    lv_obj_t *b = s_bo[i];
    int w = o->w > 0 ? o->w : 40, h = o->h > 0 ? o->h : 40;
    lv_obj_set_overflow_visible(b, o->deco & 6);
    for (int k = 0; k < 3; k++) {
        bool on = o->deco & (1 << k);
        lv_obj_t *d = s_bdeco[i][k];
        if (!on) { if (d) lv_obj_set_hidden(d, true); continue; }
        if (!d) {
            d = lv_obj_create(b);
            lv_obj_remove_style_all(d);
            lv_obj_set_ignore_layout(d, true);
            lv_obj_set_clickable(d, false);
            lv_obj_set_scrollable(d, false);
            s_bdeco[i][k] = d;
            if (k == 0) lv_obj_move_to_index(d, 0);   /* vet sang nam duoi chu */
        }
        lv_obj_set_hidden(d, false);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        if (k == 0) {
            lv_obj_set_size(d, w / 4 > 4 ? w / 4 : 4, h / 5 > 4 ? h / 5 : 4);
            lv_obj_set_pos(d, w / 5 - o->pad, h / 8 - o->pad);
            lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(d, lv_color_white(), 0);
            lv_obj_set_style_bg_opa(d, LV_OPA_50, 0);
        } else if (k == 1) {
            lv_obj_set_size(d, 1, h / 2 > 12 ? h / 2 : 12);
            lv_obj_set_pos(d, w / 2 - o->pad, h + 3 - o->pad);
            lv_obj_set_style_bg_color(d, lv_color_hex(0x64748B), 0);
        } else {
            lv_obj_set_size(d, 8, 6);
            lv_obj_set_pos(d, w / 2 - 4 - o->pad, h - 2 - o->pad);
            lv_obj_set_style_radius(d, 2, 0);
            lv_obj_set_style_bg_color(d, lv_color_hex(o->grad ? (uint32_t)o->bg2 : o->bg >= 0 ? (uint32_t)o->bg : 0x94A3B8), 0);
        }
    }
}

/* 5.1.0 fd.burst: hat bay toa (vat ly don gian, cap nhat moi khung trong timer man hinh) */
static void part_burst(const fd_berry_burst_t *bu)
{
    if (!s_bfx) return;
    uint32_t c2 = (uint32_t)bu->color;
    uint32_t light = ((((c2 >> 16) & 0xFF) + 0xFF) / 2 << 16) | ((((c2 >> 8) & 0xFF) + 0xFF) / 2 << 8) | (((c2 & 0xFF) + 0xFF) / 2);
    int made = 0;
    for (int k = 0; k < PART_N && made < bu->n; k++) {
        part_t *p = &s_part[k];
        if (p->life > 0) continue;
        if (!p->o) {
            p->o = lv_obj_create(s_bfx);
            lv_obj_remove_style_all(p->o);
            lv_obj_set_clickable(p->o, false);
            lv_obj_set_scrollable(p->o, false);
            lv_obj_set_style_radius(p->o, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(p->o, LV_OPA_COVER, 0);
        }
        float a = (float)(esp_random() % 6283) / 1000.0f, sp = 90.0f + (float)(esp_random() % 130);
        int sz = 4 + (int)(esp_random() % 5);
        p->x = bu->x;
        p->y = bu->y;
        p->vx = cosf(a) * sp;
        p->vy = sinf(a) * sp - 60.0f;
        p->ttl = p->life = (int16_t)(450 + esp_random() % 300);
        lv_obj_set_size(p->o, sz, sz);
        lv_obj_set_style_bg_color(p->o, lv_color_hex(made % 3 == 2 ? 0xFFFFFF : made % 3 == 1 ? light : c2), 0);
        lv_obj_set_style_opa(p->o, LV_OPA_COVER, 0);
        lv_obj_set_pos(p->o, (int32_t)p->x, (int32_t)p->y);
        lv_obj_set_hidden(p->o, false);
        made++;
    }
}

static void part_step(int dt)
{
    float s = (float)dt / 1000.0f;
    for (int k = 0; k < PART_N; k++) {
        part_t *p = &s_part[k];
        if (p->life <= 0 || !p->o) continue;
        p->life -= dt;
        if (p->life <= 0) { lv_obj_set_hidden(p->o, true); continue; }
        p->vy += 420.0f * s;
        p->x += p->vx * s;
        p->y += p->vy * s;
        lv_obj_set_pos(p->o, (int32_t)p->x, (int32_t)p->y);
        lv_obj_set_style_opa(p->o, (lv_opa_t)(255 * p->life / (p->ttl > 0 ? p->ttl : 1)), 0);
    }
}

/* 5.6.1: cung tron lap day. 0 o 12 gio, chieu kim dong ho. Nen la ca dia, chi bao da lap de len. */
static void berry_pie(int i, lv_obj_t *host, const fd_berry_obj_t *o)
{
    lv_obj_t *a = s_bpie[i];
    if (!o->pie || !o->vis) {
        if (a) lv_obj_set_hidden(a, true);
        return;
    }
    if (!a) {
        a = lv_arc_create(host);
        lv_obj_set_clickable(a, false);
        lv_obj_set_scrollable(a, false);
        lv_obj_set_ignore_layout(a, true);
        lv_arc_set_mode(a, LV_ARC_MODE_NORMAL);
        lv_arc_set_rotation(a, 270);
        lv_arc_set_bg_angles(a, 0, 360);
        lv_obj_set_style_arc_rounded(a, false, LV_PART_MAIN);
        lv_obj_set_style_arc_rounded(a, false, LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_MAIN);
        lv_obj_set_style_bg_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
        lv_obj_set_style_opa(a, LV_OPA_TRANSP, LV_PART_KNOB);
        lv_obj_set_style_pad_all(a, 0, LV_PART_MAIN);
        lv_obj_set_style_pad_all(a, 0, LV_PART_KNOB);
        lv_obj_move_to_index(a, 0);
        s_bpie[i] = a;
    }
    lv_obj_set_hidden(a, false);
    int d = o->w < o->h ? o->w : o->h;
    if (d < 8) d = 8;
    lv_obj_set_pos(a, 0, 0);
    lv_obj_set_size(a, o->w > 0 ? o->w : d, o->h > 0 ? o->h : d);
    int band = o->pie_w > 0 ? o->pie_w : d / 2;
    if (band > d / 2) band = d / 2;
    if (band < 4) band = 4;
    lv_obj_set_style_arc_width(a, band, LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, band, LV_PART_INDICATOR);
    uint32_t track = o->bg >= 0 ? (uint32_t)o->bg : 0xE5E7EB;
    lv_obj_set_style_arc_color(a, lv_color_hex(track), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, lv_color_hex((uint32_t)o->bg2), LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_MAIN);
    int span = o->pie_span;
    if (span <= 0) {
        lv_obj_set_style_arc_opa(a, LV_OPA_TRANSP, LV_PART_INDICATOR);
        lv_arc_set_angles(a, 0, 0);
    } else {
        if (span > 360) span = 360;
        lv_obj_set_style_arc_opa(a, LV_OPA_COVER, LV_PART_INDICATOR);
        lv_arc_set_angles(a, 0, span);
    }
}

static void berry_apply(int i, const fd_berry_obj_t *o)
{
    if (!s_bplay) return;
    if (!s_bo[i]) {
        lv_obj_t *b = lv_obj_create(s_bplay);
        lv_obj_remove_style_all(b);
        lv_obj_set_scrollable(b, false);
        lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);   /* chu chinh + dong phu (4.9.6 IPA) */
        lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_set_clickable(b, true);
        lv_obj_add_event_cb(b, btap_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(b, bdrag_cb, LV_EVENT_PRESSED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(b, bdrag_cb, LV_EVENT_PRESSING, (void *)(intptr_t)i);
        lv_obj_add_event_cb(b, bdrag_cb, LV_EVENT_RELEASED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(b);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_clickable(l, false);
        lv_obj_t *sl = lv_label_create(b);
        lv_obj_set_style_text_font(sl, &fd_font_noto_14, 0);   /* Noto co du glyph IPA */
        lv_obj_set_style_text_align(sl, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_opa(sl, LV_OPA_70, 0);
        lv_obj_set_clickable(sl, false);
        lv_obj_set_hidden(sl, true);
        s_bo[i] = b;
        s_bl[i] = l;
        s_bs[i] = sl;
        memset(&g_ui_berry_cur[i], 0, sizeof(g_ui_berry_cur[i]));
        g_ui_berry_cur[i].font = 0xFF;   /* buoc ap dung lan dau */
        g_ui_berry_cur[i].opa_now = 255;
        g_ui_berry_cur[i].scale = 256;
        /* 5.1.0: thu tu ve = thu tu id (id lon nam tren), bat ke doi tuong nao duoc tao truoc */
        int idx = 0;
        for (int j = 0; j < i; j++) if (s_bo[j]) idx++;
        lv_obj_move_to_index(b, idx);
        lv_obj_set_style_transform_pivot_x(b, LV_PCT(50), 0);
        lv_obj_set_style_transform_pivot_y(b, LV_PCT(50), 0);
    }
    lv_obj_t *b = s_bo[i], *l = s_bl[i];
    fd_berry_obj_t *c = &g_ui_berry_cur[i];
    lv_obj_set_hidden(b, !o->used || !o->vis);
    if (c->x != o->x || c->y != o->y || c->ox != o->ox) lv_obj_set_pos(b, o->x + o->ox, o->y);
    /* 5.1.0 chuyen mau, do dac, phong to, trang tri */
    bool first = c->font == 0xFF;
    if (first || c->grad != o->grad || c->bg2 != o->bg2) {
        lv_obj_set_style_bg_grad_dir(b, o->grad == 1 ? LV_GRAD_DIR_VER : o->grad == 2 ? LV_GRAD_DIR_HOR : LV_GRAD_DIR_NONE, 0);
        if (o->grad) lv_obj_set_style_bg_grad_color(b, lv_color_hex((uint32_t)o->bg2), 0);
    }
    if (first || c->opa_now != o->opa_now) lv_obj_set_style_opa(b, o->opa_now, 0);
    if (first || c->scale != o->scale) lv_obj_set_style_transform_scale(b, o->scale ? o->scale : 256, 0);
    if (first || c->deco != o->deco || c->w != o->w || c->h != o->h || c->bg != o->bg) berry_deco(i, o);
    if (c->font != o->font) {
        lv_obj_set_style_text_font(l, bfont(o->font), 0);
    }
    if (c->w != o->w || c->font == 0xFF) {
        if (o->w > 0) {
            lv_obj_set_width(b, o->w);
            lv_obj_set_width(l, lv_pct(100));
            lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
        } else {
            lv_obj_set_width(b, LV_SIZE_CONTENT);
            lv_obj_set_width(l, LV_SIZE_CONTENT);
        }
    }
    if (c->h != o->h || c->font == 0xFF) {
        lv_obj_set_height(b, o->h > 0 ? o->h : LV_SIZE_CONTENT);
        lv_obj_center(l);
    }
    if (o->pie) lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    else if (c->bg != o->bg || c->font == 0xFF) {
        lv_obj_set_style_bg_opa(b, o->bg < 0 ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
        if (o->bg >= 0) lv_obj_set_style_bg_color(b, lv_color_hex((uint32_t)o->bg), 0);
    }
    if (c->bw != o->bw || c->bc != o->bc || c->font == 0xFF) {
        lv_obj_set_style_border_width(b, o->bw, 0);
        lv_obj_set_style_border_color(b, lv_color_hex((uint32_t)o->bc), 0);
    }
    if (c->radius != o->radius || c->font == 0xFF) lv_obj_set_style_radius(b, o->radius, 0);
    if (c->pad != o->pad || c->font == 0xFF) lv_obj_set_style_pad_all(b, o->pad, 0);
    if (c->fg != o->fg || c->font == 0xFF) lv_obj_set_style_text_color(l, lv_color_hex((uint32_t)o->fg), 0);
    if (strcmp(c->txt, o->txt) != 0 || c->font == 0xFF) lv_label_set_text(l, o->txt);
    lv_obj_t *sl = s_bs[i];
    if (c->w != o->w || c->font == 0xFF) {
        lv_obj_set_width(sl, o->w > 0 ? lv_pct(100) : LV_SIZE_CONTENT);
        lv_label_set_long_mode(sl, o->w > 0 ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_CLIP);
    }
    if (c->fg != o->fg || c->font == 0xFF) lv_obj_set_style_text_color(sl, lv_color_hex((uint32_t)o->fg), 0);
    if (strcmp(c->sub, o->sub) != 0 || c->font == 0xFF) {
        lv_label_set_text(sl, o->sub);
        lv_obj_set_hidden(sl, !o->sub[0]);
    }
    berry_pie(i, b, o);
    *c = *o;
}

static void berry_err_async(void *a);
static void berry_over_async(void *a);
static char s_berr[96];

/* 5.7.8: khung moi tu fd_video -> lop video (task LVGL). Landscape: 320x180 tai (0, 0); doc (W < 320): thu nho vua
 * be ngang, goc trai tren. Hop thoai / bang nhanh mo -> tam dung, dong -> phat tiep; tat man -> tam dung. */
static void vimg_del_cb(lv_event_t *e) { (void)e; s_vimg = NULL; }   /* man bi xoa truoc: khong giu con tro treo */

static void video_tick(bool ui_paused)
{
    if (!s_bplay) return;
    int st = fd_video_state();
    if ((ui_paused || fd_display_is_asleep()) && st == FD_VIDEO_PLAYING) {
        fd_video_pause();
        s_vpaused_ui = ui_paused;
    } else if (!ui_paused && s_vpaused_ui) {
        s_vpaused_ui = false;
        if (st == FD_VIDEO_PAUSED) fd_video_resume();
    }
    uint32_t seq = 0;
    const uint8_t *px = fd_video_frame_take(&seq);
    if (!px) {
        if (s_vimg) lv_obj_set_hidden(s_vimg, true);
        return;
    }
    if (!s_vimg) {
        s_vimg = lv_image_create(lv_obj_get_parent(s_bplay));
        lv_obj_set_clickable(s_vimg, false);
        lv_obj_add_event_cb(s_vimg, vimg_del_cb, LV_EVENT_DELETE, NULL);
        lv_obj_move_to_index(s_vimg, lv_obj_get_index(s_bplay));   /* ngay duoi s_bplay: thu tu lop Berry giu nguyen */
        int32_t W = lv_display_get_horizontal_resolution(NULL);
        if (W < FD_VIDEO_W) {
            lv_image_set_pivot(s_vimg, 0, 0);
            lv_image_set_scale(s_vimg, (uint32_t)(W * 256 / FD_VIDEO_W));
        }
        s_vseq = seq - 1;
    }
    /* 5.8.7 Video yeu thich: khung 320x180 can giua theo chieu doc vung kich ban (vien den tren / duoi do Berry ve);
     * clip Word Hunt giu sat tren nhu cu. Dat moi nhip: may co the chuyen giua hai che do ma khong tao lai lop anh. */
    int32_t vy = lv_obj_get_y(s_bplay);
    if (fd_vfav_index() >= 0) {
        int32_t W = lv_display_get_horizontal_resolution(NULL);
        int32_t vh = W < FD_VIDEO_W ? FD_VIDEO_H * W / FD_VIDEO_W : FD_VIDEO_H;
        int32_t ah = lv_obj_get_height(s_bplay);
        if (ah > vh) vy += (ah - vh) / 2;
    }
    if (lv_obj_get_x(s_vimg) != lv_obj_get_x(s_bplay) || lv_obj_get_y(s_vimg) != vy) lv_obj_set_pos(s_vimg, lv_obj_get_x(s_bplay), vy);
    if (seq != s_vseq || px != s_vdsc.data) {
        memset(&s_vdsc, 0, sizeof(s_vdsc));
        s_vdsc.header.magic = LV_IMAGE_HEADER_MAGIC;
        s_vdsc.header.cf = LV_COLOR_FORMAT_RGB565;
        s_vdsc.header.w = FD_VIDEO_W;
        s_vdsc.header.h = FD_VIDEO_H;
        s_vdsc.header.stride = FD_VIDEO_W * 2;
        s_vdsc.data_size = FD_VIDEO_W * FD_VIDEO_H * 2;
        s_vdsc.data = px;
        lv_image_cache_drop(&s_vdsc);   /* cung dia chi dsc, du lieu moi: bo cache */
        lv_image_set_src(s_vimg, &s_vdsc);
        lv_obj_invalidate(s_vimg);
        s_vseq = seq;
    }
    lv_obj_set_hidden(s_vimg, false);
}

static void berry_tick_cb(lv_timer_t *t)
{
    (void)t;
    if (s_view != V_BERRY || !s_berry_on) return;
    bool p = paused();
    fd_berry_pause(p);
    fd_berry_misc_t m;
    uint64_t d = fd_berry_sync(g_ui_berry_tmp, &m);
    /* 5.7.6: mac dinh cho tat man nhu cac man khac; chi fd.awake(true) (wake = 1) moi giu man sang.
     * Truoc day wake = 0 (khong goi fd.awake) cung giu man sang -> moi man Berry / FDict AI khong bao gio tat, khong ngu sau. */
    bool keep = m.wake == 1;
    if (!p && s_pkg.direct) {
        bool touch = false;
        for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in))
            if (lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) touch = true;
        if (touch) {
            s_ai_act_tick = lv_tick_get();
            s_ai_parked = false;
        }
        bool active = fd_assist_active();
        if (active) {
            fd_ai_state_t st = fd_assist_state();
            int64_t talk = fd_assist_talk_ms();
            if (talk != s_ai_talk_seen) { s_ai_talk_seen = talk; s_ai_talk_tick = lv_tick_get(); }
            bool busy = st == FD_AI_THINKING || st == FD_AI_SPEAKING;   /* AI dang nghi / dang noi: khong cat giua cau */
            if (busy || fd_audio_duplex_playing()) s_ai_talk_tick = lv_tick_get();
            bool idle = lv_tick_elaps(s_ai_act_tick) >= AI_PARK_MS && lv_tick_elaps(s_ai_talk_tick) >= AI_PARK_MS;
            if (!busy && (fd_display_is_asleep() || idle)) {
                ESP_LOGI(TAG, "FDict AI nghi: dong phien (%s)", fd_display_is_asleep() ? "tat man" : "khong hoat dong");
                fd_assist_disconnect();
                s_ai_parked = true;
            }
        }
        if (keep && !active && !fd_video_is_active()) keep = false;   /* phien AI da dong / khong co video: cho man tu tat */
    }
    if (!p && keep) lv_display_trigger_activity(NULL);
    video_tick(p);
    for (int i = 0; i < FD_BERRY_OBJ_MAX; i++)
        if (d & (1ull << i)) berry_apply(i, &g_ui_berry_tmp[i]);
    berry_drain();
    if (m.bg_dirty) {
        lv_obj_set_style_bg_color(s_bplay, lv_color_hex((uint32_t)m.bg_color & 0xFFFFFFu), 0);
        lv_obj_set_style_bg_opa(s_bplay, LV_OPA_COVER, 0);
    }
    if (m.qr_dirty && s_bplay) {
        if (!m.qr_vis) {
            if (s_bqr_wrap) lv_obj_set_hidden(s_bqr_wrap, true);
        } else {
            if (!s_bqr_wrap) {
                s_bqr_wrap = lv_obj_create(s_bplay);
                lv_obj_remove_style_all(s_bqr_wrap);
                lv_obj_set_size(s_bqr_wrap, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
                lv_obj_set_style_bg_color(s_bqr_wrap, lv_color_white(), 0);
                lv_obj_set_style_bg_opa(s_bqr_wrap, LV_OPA_COVER, 0);
                lv_obj_set_style_pad_all(s_bqr_wrap, 6, 0);
                lv_obj_set_style_border_width(s_bqr_wrap, 1, 0);
                lv_obj_set_style_border_color(s_bqr_wrap, lv_color_hex(0xE5E7EB), 0);
                lv_obj_set_style_radius(s_bqr_wrap, 8, 0);
                lv_obj_set_scrollable(s_bqr_wrap, false);
                lv_obj_set_clickable(s_bqr_wrap, false);
                s_bqr = lv_qrcode_create(s_bqr_wrap);
                lv_qrcode_set_dark_color(s_bqr, lv_color_black());
                lv_qrcode_set_light_color(s_bqr, lv_color_white());
            }
            lv_qrcode_set_size(s_bqr, m.qr_px > 0 ? m.qr_px : 72);
            if (strcmp(s_bqr_url, m.qr_url) != 0) {
                lv_qrcode_update(s_bqr, m.qr_url, strlen(m.qr_url));
                strlcpy(s_bqr_url, m.qr_url, sizeof(s_bqr_url));
            }
            lv_obj_set_pos(s_bqr_wrap, m.qr_x, m.qr_y);
            lv_obj_set_hidden(s_bqr_wrap, false);
            lv_obj_move_foreground(s_bqr_wrap);
        }
    }
    if (s_pkg.direct) fd_assist_prefs_flush();
    if (s_bplay) {
        lv_indev_t *in = lv_indev_active();
        if (!in) in = lv_indev_get_next(NULL);
        if (in && lv_indev_get_type(in) == LV_INDEV_TYPE_POINTER && lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) {
            lv_point_t pt;
            lv_indev_get_point(in, &pt);
            lv_area_t a;
            lv_obj_get_coords(s_bplay, &a);
            if (pt.x >= a.x1 && pt.x <= a.x2 && pt.y >= a.y1 && pt.y <= a.y2)
                fd_berry_pan((int)(pt.x - a.x1), (int)(pt.y - a.y1));
        }
    }
    for (int k = 0; k < m.nburst && k < FD_BERRY_BURST_Q; k++) part_burst(&m.burst[k]);
    if (!p) part_step(GM_TICK_MS);
    if (m.hud_dirty) {
        if (m.lives > s_blives_max) s_blives_max = m.lives > GM_LIVES ? GM_LIVES : m.lives;
        s_score = m.score;
        s_level = m.level;
        berry_hud(&m);
    }
    if (m.say[0]) {
        if (s_rep) {
            const fd_pron_cfg_t pc = {FD_PRON_PICO_ONLY, 1, false};
            ui_pron_say_cfg(m.say, &pc);
        } else {
            fd_audio_feedback(true);
        }
    } else if (m.sound == 2) {
        fd_audio_alarm();
    } else if (m.sound >= 0) {
        fd_audio_feedback(m.sound == 1);
    }
    if (m.state == FD_BERRY_OVER) {
        s_score = m.over_score;
        s_right = m.over_right;
        if (m.over_right >= 0) s_level = m.over_level;
        lv_timer_pause(s_timer);
        lv_async_call(berry_over_async, NULL);
    } else if (m.state == FD_BERRY_ERROR) {
        strlcpy(s_berr, m.err, sizeof(s_berr));
        lv_timer_pause(s_timer);
        lv_async_call(berry_err_async, NULL);
    }
}

static void berry_over_async(void *a) { (void)a; if (s_body && s_view == V_BERRY) show_over(); }
static void berry_err_async(void *a)
{
    (void)a;
    if (!s_body || s_view != V_BERRY) return;
    fd_game_mark_broken(s_cur);
    char hint[96];
    strlcpy(hint, s_berr, sizeof(hint));
    show_msg(_("GAME_SCRIPT_ERR"), hint);
}

/* fd.measure: chay trong task VM nen phai khoa LVGL; khoa that bai (dang ban) -> fd_berry uoc luong */
static bool berry_measure(const char *txt, int font, int maxw, int *w, int *h)
{
    if (!fd_display_lock(20)) return false;
    lv_point_t sz;
    lv_text_get_size(&sz, txt, bfont((uint8_t)font), 0, 0, maxw, LV_TEXT_FLAG_NONE);
    fd_display_unlock();
    *w = sz.x;
    *h = sz.y;
    return true;
}

static const char *berry_tr(const char *k) { return _(k); }
static bool berry_ai_connect(void)
{
    if (s_ai_parked) return false;   /* 5.7.6: dang nghi (khong hoat dong / tat man): cho nguoi dung cham / bam */
    return fd_assist_connect();
}
static void berry_ai_disconnect(void) { fd_assist_disconnect(); }
static bool berry_ai_listen(bool on) { return fd_assist_listen(on); }
static void berry_ai_abort(void) { fd_assist_abort(); }
static bool berry_ai_text(const char *t) { return fd_assist_text(t); }
static int berry_ai_state(void) { return (int)fd_assist_state(); }
static int berry_ai_level(void) { return fd_assist_level(); }
static bool berry_ai_poll(int *kind, char *text, size_t cap) { return fd_assist_poll(kind, text, cap); }
static bool berry_ai_config(const char *key, char *out, size_t cap)
{
    if (key && !strcmp(key, "ui")) {
        if (!out || !cap) return false;
        fd_lang_t l = fd_i18n_get_lang();
        strlcpy(out, l == FD_LANG_FR ? "fr" : (l == FD_LANG_EN ? "en" : "vi"), cap);
        return true;
    }
    if (key && !strcmp(key, "qr")) {
        if (!out || !cap) return false;
        strlcpy(out, "1", cap);
        return true;
    }
    if (key && !strcmp(key, "web")) {
        if (!out || !cap) return false;
        strlcpy(out, fd_ota_base_url(), cap);
        size_t n = strlen(out);
        while (n > 0 && out[n - 1] == '/') out[--n] = 0;
        return out[0] != 0;
    }
    return fd_assist_config(key, out, cap);
}
static bool berry_ai_config_set(const char *key, const char *val) { return fd_assist_config_set(key, val); }
static const fd_berry_ai_t s_berry_ai = {
    .connect = berry_ai_connect, .disconnect = berry_ai_disconnect, .listen = berry_ai_listen,
    .abort = berry_ai_abort, .text = berry_ai_text, .state = berry_ai_state, .level = berry_ai_level,
    .poll = berry_ai_poll, .config = berry_ai_config, .config_set = berry_ai_config_set,
};
static void berry_video_stop(void) { fd_video_stop(); }
static const fd_berry_video_t s_berry_video = {
    .search = fd_video_search, .play = fd_video_play, .pause = fd_video_pause, .resume = fd_video_resume,
    .loop = fd_video_set_loop, .stop = berry_video_stop, .state = fd_video_state, .count = fd_video_clip_count,
    .text = fd_video_clip_text, .title = fd_video_clip_title, .err = fd_video_err,
    .progress = fd_video_progress,
    .fav_list = fd_vfav_list, .fav_count = fd_vfav_count, .fav_title = fd_vfav_title, .fav_channel = fd_vfav_channel,
    .fav_play = fd_vfav_play, .fav_seek = fd_vfav_seek, .fav_pos_ms = fd_vfav_pos_ms, .fav_dur_ms = fd_vfav_dur_ms,
    .fav_seg = fd_vfav_segment, .fav_segs = fd_vfav_segments, .fav_buffering = fd_vfav_buffering,
};
/* 5.7.8 Word Hunt: Bo tu dang chon + nho Chu de khi mo man Bo tu tu man thiet lap */
static int s_berry_setup;
static int berry_deck_mode(void)
{
    fd_sync_pick_t p;
    fd_sync_pick_get(&p);
    int md = (int)p.mode;
    return md >= 0 && md <= (int)FD_SYNC_PICK_SRS ? md : 0;   /* 3 = Lap lai ngat quang */
}
static int berry_deck_nsel(void)
{
    fd_sync_pick_t p;
    fd_sync_pick_get(&p);
    return p.nsel;
}
static int berry_setup_get(void) { return s_berry_setup; }
static void berry_setup_set(int v) { s_berry_setup = v < 0 ? 0 : v > 255 ? 255 : v; }
static const fd_berry_host_t s_berry_host = {.tr = berry_tr, .ai = &s_berry_ai, .video = &s_berry_video,
                                            .deck_mode = berry_deck_mode, .deck_nsel = berry_deck_nsel,
                                            .setup_get = berry_setup_get, .setup_set = berry_setup_set};

static void show_berry(void)
{
    size_t len = 0;
    char *script = fd_game_script(s_cur, &len);
    if (!script) {   /* 4.9.9: goi hong / thieu -> xoa slot, ve luoi, cham lai la tai lai */
        fd_game_remove(s_cur);
        s_have_pkg = false;
        fd_ui_toast(_("GAME_BROKEN"));
        show_home();
        return;
    }
    if (s_pkg.direct) fd_assist_prefs_load();
    s_view = V_BERRY;
    body_reset();
    s_bwords = NULL;
    if (s_nw > 0) {
        s_bwords = malloc(sizeof(fd_berry_word_t) * (size_t)s_nw);
        if (!s_bwords) { free(script); show_msg(_("MEMORY_ERROR"), NULL); return; }
    }
    for (int i = 0; i < s_nw; i++) {
        s_bwords[i].en = s_words[i].en;
        s_bwords[i].vi = s_words[i].vi;
        s_bwords[i].ipa = s_words[i].ipa;   /* 4.9.6 fd.ipa */
        s_bwords[i].wid = s_words[i].wid;   /* 5.7.8 fd.wid / fd.result */
    }
    lv_obj_set_style_pad_all(s_body, 0, 0);
    lv_obj_set_layout(s_body, LV_LAYOUT_NONE);
    int32_t W = lv_display_get_horizontal_resolution(NULL), H = lv_display_get_vertical_resolution(NULL);
    ui_btn_side_t side = ui_btn_side();
    bool top = side == UI_BTN_TOP;
    s_blives_max = 0;
    int hud = (s_pkg.plain || s_pkg.direct) ? 0 : GM_HUD;
    if (hud) mk_hud(top ? H - hud : 0, W);   /* tao du GM_LIVES cham (an), berry_hud hien theo so mang */
    s_bplay = lv_obj_create(s_body);
    lv_obj_remove_style_all(s_bplay);
    lv_obj_set_pos(s_bplay, 0, top ? 0 : hud);
    lv_obj_set_size(s_bplay, W, H - hud);
    if (s_pkg.plain && s_dir) {
        plain_bg(true);
        lv_obj_set_style_bg_color(s_bplay, lv_color_hex(0x111827), 0);
        lv_obj_set_style_bg_opa(s_bplay, LV_OPA_COVER, 0);
    }
    lv_obj_set_scrollable(s_bplay, false);
    lv_obj_set_clickable(s_bplay, false);
    s_bfx = lv_obj_create(s_body);   /* 5.1.0 lop hat tren cung, khong nhan cham */
    lv_obj_remove_style_all(s_bfx);
    lv_obj_set_pos(s_bfx, 0, top ? 0 : hud);
    lv_obj_set_size(s_bfx, W, H - hud);
    lv_obj_set_scrollable(s_bfx, false);
    lv_obj_set_clickable(s_bfx, false);
    memset(s_part, 0, sizeof(s_part));
    memset(s_bdeco, 0, sizeof(s_bdeco));
    memset(s_bpie, 0, sizeof(s_bpie));
    static const char *const SIDE[] = {"top", "right", "bottom", "left"};
    int si = side == UI_BTN_TOP ? 0 : side == UI_BTN_RIGHT ? 1 : side == UI_BTN_BOTTOM ? 2 : 3;
    fd_berry_cfg_t cfg = {
        .script = script, .len = len, .words = s_bwords, .nwords = s_nw, .w = W, .h = H - hud, .side = SIDE[si],
        .measure = berry_measure, .host = &s_berry_host,
    };
    /* fd.opt: cai dat nguoi choi + config goi (goi catch / berry) hoac mac dinh Hung tu dung san */
    fd_game_cfg_t gc = s_pkg;
    cfg.opts = (fd_berry_opts_t){
        .dir = s_dir, .spd = s_spd, .rep = s_rep, .fall_ms = gc.fall_ms, .min_ms = gc.min_ms,
        .every = gc.every, .ramp_pct = gc.ramp_pct, .lives = gc.lives,
    };
    s_score = 0;
    s_level = 0;
    s_right = -1;
    if (!fd_berry_start(&cfg)) {
        free(script);
        show_msg(_("MEMORY_ERROR"), NULL);
        return;
    }
    s_berry_on = true;
    s_ai_parked = false;
    s_ai_act_tick = s_ai_talk_tick = lv_tick_get();
    s_ai_talk_seen = fd_assist_talk_ms();
    strlcpy(s_auto_id, s_cur, sizeof(s_auto_id));
    s_auto_sess = s_auto_id[0] != 0;
    if (s_auto_sess) {
        s_auto_t0 = lv_tick_get();
        fd_sync_session_begin(s_auto_id);
    }
    fd_berry_misc_t m = {.score = 0, .lives = -1, .level = 0};
    berry_hud(&m);
    s_timer = lv_timer_create(berry_tick_cb, GM_TICK_MS, NULL);
}

/* ---------- KET THUC ---------- */
static void again_cb(lv_event_t *e) { (void)e; lv_async_call(start_async, NULL); }

static void show_over(void)
{
    if (s_score > s_best && s_score > 0) {
        s_new_best = true;
        s_best = s_score;
    }
    rec_add(s_score);   /* 4.9.2: bang ky luc rieng tung tro choi */
    s_view = V_OVER;
    s_over_at = lv_tick_get();
    body_reset();
    lv_obj_set_flex_align(s_body, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    label(s_body, _("GAME_OVER"), &fd_font_noto_18, FD_COLOR_PRIMARY_TEXT);
    char t[64];
    snprintf(t, sizeof(t), "%d", s_score);
    lv_obj_t *n = lv_label_create(s_body);
    lv_obj_set_style_text_font(n, &fd_font_mont_32, 0);
    lv_obj_set_style_text_color(n, lv_color_hex(s_new_best ? C_OK : FD_COLOR_TEXT), 0);
    lv_label_set_text(n, t);
    if (s_new_best && s_score > 0) {
        label(s_body, _("GAME_NEW_BEST"), &fd_font_noto_18, C_OK);
    } else {
        snprintf(t, sizeof(t), _("GAME_BEST_N"), s_best);
        label(s_body, t, &fd_font_noto_14, FD_COLOR_TEXT_MUTED);
    }
    if (s_right >= 0) {
        snprintf(t, sizeof(t), _("GAME_RIGHT_N"), s_right, s_level);
        label(s_body, t, &fd_font_noto_14, FD_COLOR_TEXT_MUTED);
    }
    lv_obj_t *r = row(s_body);
    ui_gate_btn(r, _("BACK"), false, msg_back_cb);
    ui_gate_btn(r, _("SEN_AGAIN"), true, again_cb);
}

/* ---------- LUOI TRO CHOI (kieu Home) ----------
 * 4.9.6: chi cac tro choi trong danh sach may chu + goi dang cai (khong con tro choi dung san).
 * Chua tai (hoac khac ban dang cai) = o mo; cham = tai ve (tien do hien tren o) roi vao choi ngay.
 * Da tai = cham mo man rieng cua tro choi (Bat dau, Cai dat, Ky luc). Chi 1 goi cai: cai game khac thi game cu mo lai.
 * Khong mang: chi hien goi dang cai; chua cai goi nao thi bao ro can mang de tai. */
#define GT_H_PORT 84
#define GT_GAP_COL 8
#define GT_GAP_ROW 12
#define GT_INST    (-10)  /* - (10 + i): goi da cai thu i khong co trong danh sach (khong mang / da go) */

static void on_render(void);
static void grid_build(void);

static void load_ovl_open(const char *txt)
{
    if (!s_load_ovl) s_load_ovl = ui_loading_open(txt, &s_load_lbl);
    else ui_loading_set(s_load_lbl, txt);
    if (s_on_timer) lv_timer_set_period(s_on_timer, 100);
}

static void load_ovl_close(void)
{
    ui_loading_close(&s_load_ovl);
    s_load_lbl = NULL;
    if (s_on_timer) lv_timer_set_period(s_on_timer, 300);
}
static void open_menu_async(void *a) { (void)a; if (s_body && s_view == V_HOME) show_menu(); }
static void play_new_async(void *a)
{
    (void)a;
    if (!s_body || s_view != V_HOME) return;
    inst_reload();
    start();   /* 4.9.1: tai xong choi ngay (s_cur = game vua tai) */
}


static const fd_game_entry_t *entry_find(const char *id)
{
    for (int i = 0; i < s_nentries; i++) if (!strcmp(s_entries[i].id, id)) return &s_entries[i];
    return NULL;
}

/* 5.4.9: tai mot lan khi danh sach da luu co ban moi hon hoac chua cai. */
static void dl_begin(const fd_game_entry_t *g, lv_obj_t *tile_btn)
{
    if (!fd_net_is_connected()) { load_ovl_close(); fd_ui_toast(_("GAME_NEED_WIFI")); return; }
    if (!fd_ota_is_paired()) { load_ovl_close(); fd_ui_toast(_("PAIR_TO_STUDY")); return; }
    if (!fd_game_install(g)) {
        load_ovl_close();
        fd_ui_toast(_("GAME_BUSY"));
        return;
    }
    strlcpy(s_dl_id, g->id, sizeof(s_dl_id));
    select_game(g->id);
    s_dl_lbl = tile_btn ? lv_obj_get_child(tile_btn, 1) : NULL;
    if (s_dl_lbl) {
        char t[48];
        snprintf(t, sizeof(t), _("GAME_DL_PCT"), 0);
        lv_label_set_text(s_dl_lbl, t);
    }
    if (!tile_btn) grid_build();
    s_on_seen = FD_GAME_IDLE;
    on_render();
}

/* Cham o: dung danh sach da luu, KHONG goi API kiem tra. */
static void tile_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_dlg || s_view != V_HOME || s_load_ovl) return;
    fd_game_status_t st;
    fd_game_get(&st);
    if (st.state == FD_GAME_DOWNLOADING) {
        char t[48];
        snprintf(t, sizeof(t), _("GAME_DL_PCT"), st.pct);
        load_ovl_open(t);
        return;
    }
    const char *id = NULL;
    const fd_game_entry_t *g = NULL;
    int inst_k = -1;
    if (i <= GT_INST) {
        int k = GT_INST - i;
        if (k < 0 || k >= s_ninst) return;
        inst_k = k;
        id = s_inst[k].id;
        g = entry_find(id);
    } else {
        if (i < 0 || i >= s_nentries) return;
        g = &s_entries[i];
        id = g->id;
        inst_k = inst_find(id);
    }
    bool local_ok = inst_k >= 0 && s_inst[inst_k].runnable;
    if (!fd_net_is_connected()) {
        if (local_ok) { select_game(id); lv_async_call(open_menu_async, NULL); return; }
        if (inst_k >= 0) {
            char t[64];
            snprintf(t, sizeof(t), _("GAME_NEED_FW"), s_inst[inst_k].min_fw[0] ? s_inst[inst_k].min_fw : "?");
            fd_ui_toast(t);
            return;
        }
        fd_ui_toast(_("GAME_NEED_WIFI"));
        return;
    }
    if (!fd_ota_is_paired()) {
        if (local_ok) { select_game(id); lv_async_call(open_menu_async, NULL); return; }
        fd_ui_toast(_("PAIR_TO_STUDY"));
        return;
    }
    if (!g) {
        if (!fd_game_has_list()) kick_sync_if_idle();
        if (local_ok) { select_game(id); lv_async_call(open_menu_async, NULL); return; }
        if (inst_k >= 0) {
            char t[64];
            snprintf(t, sizeof(t), _("GAME_NEED_FW"), s_inst[inst_k].min_fw[0] ? s_inst[inst_k].min_fw : "?");
            fd_ui_toast(t);
            return;
        }
        fd_ui_toast(_("GAME_ERR_GONE_T"));
        return;
    }
    if (entry_state(g) == G_OK && local_ok) { select_game(id); lv_async_call(open_menu_async, NULL); return; }
    if (!g->supported) {
        if (local_ok) { select_game(id); lv_async_call(open_menu_async, NULL); return; }
        char t[64];
        snprintf(t, sizeof(t), _("GAME_NEED_FW"), g->min_fw[0] ? g->min_fw : "?");
        fd_ui_toast(t);
        return;
    }
    char t[48];
    snprintf(t, sizeof(t), _("GAME_DL_PCT"), 0);
    load_ovl_open(t);
    dl_begin(g, lv_event_get_current_target(e));
}

static lv_obj_t *tile(lv_obj_t *grid, int32_t w, const lv_image_dsc_t *icon, const char *name, bool dim, int code)
{
    /* giong o Home (scr_home.c tile): nen trong, icon 3D 48 px + ten Noto 14 toi da 2 dong */
    lv_obj_t *b = lv_button_create(grid);
    lv_obj_remove_style_all(b);
    lv_obj_set_size(b, w, GT_H_PORT);
    lv_obj_set_style_radius(b, 12, LV_PART_MAIN | LV_STATE_ANY);
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(FD_COLOR_PRIMARY), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, LV_OPA_20, LV_STATE_PRESSED);
    lv_obj_set_style_pad_all(b, 2, 0);
    lv_obj_set_style_pad_ver(b, 0, 0);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(b, 0, 0);
    if (dim) lv_obj_set_style_opa(b, LV_OPA_40, 0);   /* chua tai = mo */
    lv_obj_t *ic = lv_image_create(b);
    lv_image_set_src(ic, icon);
    lv_obj_set_clickable(ic, false);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &fd_font_noto_14, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0x111827), 0);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(l, -4, 0);
    lv_obj_set_style_max_height(l, 40, 0);
    lv_label_set_text(l, name);
    lv_obj_set_clickable(l, false);
    lv_obj_add_event_cb(b, tile_cb, LV_EVENT_CLICKED, (void *)(intptr_t)code);
    return l;
}

static void grid_build(void)
{
    if (!s_grid) return;
    lv_obj_clean(s_grid);
    s_dl_lbl = NULL;
    int32_t gw = lv_display_get_horizontal_resolution(NULL) - 12;
    int32_t tw = (gw - 2 * GT_GAP_COL) / 3;
    fd_game_status_t st;
    fd_game_get(&st);
    bool online = fd_net_is_connected() && fd_ota_is_paired();
    bool dl = st.state == FD_GAME_DOWNLOADING && s_dl_id[0];
    for (int i = 0; i < s_nentries; i++) {
        const fd_game_entry_t *g = &s_entries[i];
        gstate_t gs = entry_state(g);
        int k = inst_find(g->id);
        bool local_ok = k >= 0 && s_inst[k].runnable;
        bool inst = local_ok && (gs == G_OK || !online);
        bool mine = dl && !strcmp(g->id, s_dl_id);
        char nm[96];
        if (mine) {
            snprintf(nm, sizeof(nm), _("GAME_DL_PCT"), st.pct);
        } else if (inst) {
            strlcpy(nm, fd_i18n_feat_loc(g->id, g->name_l, g->name), sizeof(nm));
        } else if (!g->supported) {
            snprintf(nm, sizeof(nm), _("GAME_NEED_FW"), g->min_fw[0] ? g->min_fw : "?");
        } else if (gs == G_OLD) {
            strlcpy(nm, _("GAME_NEED_UPDATE"), sizeof(nm));   /* 4.9.3: ban cu = mo + Can cap nhat, cham de tai */
        } else {
            strlcpy(nm, fd_i18n_feat_loc(g->id, g->name_l, g->name), sizeof(nm));
        }
        lv_obj_t *l = tile(s_grid, tw, game_icon(g->icon), nm, !inst, i);
        if (mine) s_dl_lbl = l;
    }
    /* goi da cai khong co trong danh sach (chua co danh sach / may chu da go): van choi duoc */
    for (int k = 0; k < s_ninst; k++) {
        bool listed = false;
        for (int i = 0; i < s_nentries && !listed; i++) listed = !strcmp(s_entries[i].id, s_inst[k].id);
        if (listed) continue;
        const fd_game_cfg_t *c = &s_inst[k];
        char nm[64];
        if (c->runnable) strlcpy(nm, fd_i18n_feat_loc(c->id, c->name_l, c->name), sizeof(nm));
        else snprintf(nm, sizeof(nm), _("GAME_NEED_FW"), c->min_fw[0] ? c->min_fw : "?");
        tile(s_grid, tw, game_icon(c->icon), nm, !c->runnable, GT_INST - k);
    }
    lv_obj_set_hidden(s_grid, s_ninst == 0 && s_nentries == 0);
}

/* 4.9.9: toast ngan khi tai loi: "Không tải được, <ly do>" */
static void dl_fail_toast(const char *err)
{
    const char *r;
    if (!strcmp(err, "no_wifi")) { fd_ui_toast(_("GAME_NEED_WIFI")); return; }
    if (!strcmp(err, "unpaired")) { fd_ui_toast(_("PAIR_TO_STUDY")); return; }
    if (!strcmp(err, "min_fw")) { fd_ui_toast(_("GAME_ERR_FW")); return; }
    if (!strcmp(err, "none")) r = _("GAME_ERR_GONE");
    else if (!strcmp(err, "net")) r = _("GAME_ERR_NET");
    else if (!strcmp(err, "sha256") || !strcmp(err, "format") || !strcmp(err, "too_large")) r = _("GAME_ERR_FILE");
    else if (!strcmp(err, "fs")) r = _("GAME_ERR_FS");
    else if (!strcmp(err, "nomem")) r = _("GAME_ERR_MEM");
    else r = _("GAME_ERR_SERVER");
    char t[96];
    snprintf(t, sizeof(t), _("GAME_DL_FAIL"), r);
    fd_ui_toast(t);
}

static void update_status_label(void)
{
    if (!s_on_status) return;
    if (s_nentries > 0 || s_ninst > 0) {
        lv_label_set_text(s_on_status, "");
        return;
    }
    char t[96];
    if (!fd_net_is_connected()) {
        snprintf(t, sizeof(t), "%s\n%s", _("GAME_NO_LOCAL"), _("CHECK_WIFI_RETRY"));
        lv_label_set_text(s_on_status, t);
    } else if (!fd_ota_is_paired()) {
        snprintf(t, sizeof(t), "%s\n%s", _("GAME_NO_LOCAL"), _("PAIR_TO_STUDY"));
        lv_label_set_text(s_on_status, t);
    } else if (!fd_game_has_list()) {
        snprintf(t, sizeof(t), "%s\n%s", _("NO_OFFLINE_DATA_YET"), _("SYNC_AUTO_HINT"));
        lv_label_set_text(s_on_status, t);
    } else {
        lv_label_set_text(s_on_status, _("GAME_NONE_ONLINE"));
    }
}

static void on_render(void)
{
    if (!s_on_status || s_view != V_HOME) return;
    fd_game_status_t st;
    fd_game_get(&st);
    bool online = fd_net_is_connected(), paired = fd_ota_is_paired();
    if (online != s_on_net || paired != s_on_pair) {
        s_on_net = online;
        s_on_pair = paired;
        if (!fd_game_has_list() && online && paired) kick_sync_if_idle();
        grid_build();
        update_status_label();
    }
    if (st.list_seq != s_list_seq) {
        s_list_seq = st.list_seq;
        s_dl_fail_id[0] = 0;
        if (!s_entries) s_entries = ps_alloc(sizeof(fd_game_entry_t) * FD_GAME_LIST_MAX);
        s_nentries = s_entries ? fd_game_list_cached(s_entries, FD_GAME_LIST_MAX) : 0;
        inst_reload();
        grid_build();
        update_status_label();
    }
    char t[96];
    bool first = s_on_seen != st.state;
    s_on_seen = st.state;
    if (s_list_spin) lv_obj_set_hidden(s_list_spin, true);
    switch (st.state) {
    case FD_GAME_DOWNLOADING:
        snprintf(t, sizeof(t), _("GAME_DL_PCT"), st.pct);
        if (s_dl_lbl) lv_label_set_text(s_dl_lbl, t);
        if (s_load_lbl) ui_loading_set(s_load_lbl, t);
        lv_label_set_text(s_on_status, "");
        break;
    case FD_GAME_DONE:
        if (first) {
            bool had_ovl = s_load_ovl != NULL;
            load_ovl_close();
            s_dl_id[0] = 0;
            if (had_ovl) lv_async_call(play_new_async, NULL);
            else { inst_reload(); grid_build(); }
        }
        break;
    case FD_GAME_ERROR:
        if (first && st.install) {
            bool had_ovl = s_load_ovl != NULL;
            char did[FD_GAME_ID_LEN];
            strlcpy(did, s_dl_id, sizeof(did));
            load_ovl_close();
            s_dl_id[0] = 0;
            if (!strcmp(st.err, "reset")) { inst_reload(); grid_build(); break; }
            inst_reload();
            int k = did[0] ? inst_find(did) : -1;
            bool local_ok = k >= 0 && s_inst[k].runnable;
            if (had_ovl && local_ok) {
                strlcpy(s_dl_fail_id, did, sizeof(s_dl_fail_id));
                grid_build();
                select_game(did);
                lv_async_call(open_menu_async, NULL);
                break;
            }
            grid_build();
            if (had_ovl) dl_fail_toast(st.err);
        }
        break;
    default:
        break;
    }
}

/* ---------- 4.9.7 DAT LAI ---------- */
static bool s_reset_dlg;
/* Xoa cai dat + ky luc moi tro choi trong NVS fd: "gs"/"gr" + 8 hex va khoa cu gm_* (khong dung khoa module khac). */
static bool nvs_game_key(const char *k)
{
    if (strlen(k) == 10 && k[0] == 'g' && (k[1] == 's' || k[1] == 'r') && strspn(k + 2, "0123456789abcdef") == 8) return true;
    return !strcmp(k, K_DIR) || !strcmp(k, K_SPD) || !strcmp(k, K_REP) || !strcmp(k, K_BEST) || !strcmp(k, K_PBST) ||
           !strcmp(k, K_PID);
}

/* 5.0.0: gom khoa roi xoa, lap den khi khong con khoa game (khong gioi han so game); tra so khoa con lai (0 = sach). */
static int nvs_games_erase(void)
{
    enum { KMAX = 48 };
    char (*keys)[NVS_KEY_NAME_MAX_SIZE] = ps_alloc(sizeof(*keys) * KMAX);
    if (!keys) return -1;
    int total = 0, n;
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READWRITE, &h) != ESP_OK) { free(keys); return -1; }
    for (int pass = 0; pass < 8; pass++) {
        n = 0;
        nvs_iterator_t it = NULL;
        esp_err_t r = nvs_entry_find(NVS_DEFAULT_PART_NAME, "fd", NVS_TYPE_ANY, &it);
        while (r == ESP_OK && n < KMAX) {
            nvs_entry_info_t info;
            nvs_entry_info(it, &info);
            if (nvs_game_key(info.key)) strlcpy(keys[n++], info.key, NVS_KEY_NAME_MAX_SIZE);
            r = nvs_entry_next(&it);
        }
        nvs_release_iterator(it);
        if (n == 0) break;
        for (int i = 0; i < n; i++) if (nvs_erase_key(h, keys[i]) == ESP_OK) total++;
        nvs_commit(h);
    }
    nvs_close(h);
    /* kiem lai */
    int left = 0;
    nvs_iterator_t it = NULL;
    esp_err_t r = nvs_entry_find(NVS_DEFAULT_PART_NAME, "fd", NVS_TYPE_ANY, &it);
    while (r == ESP_OK) {
        nvs_entry_info_t info;
        nvs_entry_info(it, &info);
        if (nvs_game_key(info.key)) left++;
        r = nvs_entry_next(&it);
    }
    nvs_release_iterator(it);
    free(keys);
    ESP_LOGI(TAG, "reset NVS: xoa %d khoa game, con %d", total, left);
    return left;
}

/* 5.0.0: xoa ca khi danh sach dang lam moi / dang tai (task tu bo ket qua), xong ve Home kem toast. */
static void reset_do_async(void *a)
{
    (void)a;
    s_dl_id[0] = 0;
    s_dl_fail_id[0] = 0;
    bool fs_ok = fd_game_reset();
    int left = nvs_games_erase();
    s_cur[0] = 0;
    s_have_pkg = false;
    s_nentries = 0;
    s_ninst = 0;
    bool ok = fs_ok && left == 0;
    kick_sync_if_idle();
    ui_nav_home();
    fd_ui_toast(ok ? _("GAME_RESET_DONE") : _("GAME_RESET_PART"));
}

static void reset_cancel_cb(lv_event_t *e) { (void)e; s_reset_dlg = false; dlg_close(); }
static void reset_ok_cb(lv_event_t *e)
{
    (void)e;
    s_reset_dlg = false;
    dlg_close();
    lv_async_call(reset_do_async, NULL);
}

static void reset_open(void)
{
    if (s_dlg) return;
    s_dlg = ui_dialog_open();
    s_reset_dlg = true;
    lv_obj_t *box = ui_dialog_box(s_dlg);
    ui_dialog_title(box, _("GAME_RESET_Q"));
    lv_obj_t *r = ui_dialog_btns(box);
    ui_dialog_btn(r, _("CANCEL"), true, reset_cancel_cb, NULL);    /* mac dinh = Huy (noi bat) */
    ui_dialog_btn(r, _("GAME_RESET_OK"), false, reset_ok_cb, NULL);
}


/* ---------- 5.0.1 XOA MOT TRO CHOI ---------- */
static bool s_del_dlg;
static void nvs_erase_keys(const char *const *keys, int n)
{
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READWRITE, &h) != ESP_OK) return;
    for (int i = 0; i < n; i++) nvs_erase_key(h, keys[i]);   /* ESP_ERR_NVS_NOT_FOUND = khong co, bo qua */
    nvs_commit(h);
    nvs_close(h);
}

/* cai dat + ky luc rieng cua id (gs/gr); "catch" con ke thua khoa cua Hung tu dung san (id rong, gm_best); goi cu gm_pbest */
static void nvs_game_erase(const char *id)
{
    char ks[12], kr[12], ls[12], lr[12];
    gm_key(ks, 's', id);
    gm_key(kr, 'r', id);
    const char *keys[6] = {ks, kr};
    int n = 2;
    if (!strcmp(id, "catch")) {
        gm_key(ls, 's', "");
        gm_key(lr, 'r', "");
        keys[n++] = ls;
        keys[n++] = lr;
        keys[n++] = K_BEST;
    }
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READONLY, &h) == ESP_OK) {
        char pid[FD_GAME_ID_LEN] = "";
        size_t m = sizeof(pid);
        bool mine = nvs_get_str(h, K_PID, pid, &m) == ESP_OK && !strcmp(pid, id);
        nvs_close(h);
        if (mine) keys[n++] = K_PBST;
    }
    nvs_erase_keys(keys, n);
    ESP_LOGI(TAG, "xoa NVS tro choi %s: %d khoa", id, n);
}

static void del_do_async(void *a)
{
    (void)a;
    if (!s_cur[0]) return;
    char id[FD_GAME_ID_LEN];
    strlcpy(id, s_cur, sizeof(id));
    if (!strcmp(s_dl_id, id)) s_dl_id[0] = 0;
    bool ok = fd_game_remove(id);
    nvs_game_erase(id);
    s_cur[0] = 0;
    s_have_pkg = false;
    s_menu_y = 0;
    fd_ui_toast(ok ? _("GAME_DEL_DONE") : _("GAME_RESET_PART"));
    if (s_body) show_home();   /* ve luoi: o game nay mo lai (inst_reload) */
}

static void del_cancel_cb(lv_event_t *e) { (void)e; s_del_dlg = false; dlg_close(); }
static void del_ok_cb(lv_event_t *e)
{
    (void)e;
    s_del_dlg = false;
    dlg_close();
    lv_async_call(del_do_async, NULL);
}

static void del_open(void)
{
    s_dlg = ui_dialog_open();
    s_del_dlg = true;
    lv_obj_t *box = ui_dialog_box(s_dlg);
    ui_dialog_title(box, _("GAME_DEL_Q"));
    lv_obj_t *r = ui_dialog_btns(box);
    ui_dialog_btn(r, _("CANCEL"), true, del_cancel_cb, NULL);   /* mac dinh = Huy */
    ui_dialog_btn(r, _("GAME_DEL_OK"), false, del_ok_cb, NULL);
}

static void del_cb(lv_event_t *e)
{
    (void)e;
    if (s_dlg || s_view != V_MENU || !s_have_pkg) return;
    del_open();
}

static void del_berry_async(void *a)
{
    (void)a;
    if (s_dlg || s_view != V_BERRY || !s_have_pkg || !s_cur[0]) return;
    del_open();
}

static void show_home(void)
{
    fd_ui_show(FD_SCR_HOME);
}

/* ---------- thoat giua van ---------- */
static void dlg_cancel_cb(lv_event_t *e) { (void)e; dlg_close(); }
static void quit_cb(lv_event_t *e) { (void)e; dlg_close(); lv_async_call(go_menu_async, NULL); }   /* ve man rieng tro choi */

static void quit_open(void)
{
    s_dlg = ui_dialog_open();
    lv_obj_t *box = ui_dialog_box(s_dlg);
    ui_dialog_title(box, _("GAME_QUIT_Q"));
    lv_obj_t *r = ui_dialog_btns(box);
    ui_dialog_btn(r, _("CANCEL"), false, dlg_cancel_cb, NULL);
    ui_dialog_btn(r, _("QUIT"), true, quit_cb, NULL);
}

/* ---------- screen ---------- */
static void build(lv_obj_t *scr)
{
    s_body = ui_page_create(scr);
    s_gate_pair = !fd_ota_is_paired();   /* 4.9.0: nhu Luyen tap va cac mo-dun hoc: chua dang nhap thi khong choi */
    if (s_gate_pair) { s_view = V_HOME; s_left_from = V_HOME; ui_pair_gate(s_body); return; }
    if (s_open_id[0]) {
        select_game(s_open_id);
        s_open_id[0] = 0;
    }
    if (s_have_pkg && s_pkg.direct) start();
    else if (s_have_pkg && s_pkg.plain) show_plain_setup();
    else if (s_have_pkg) show_menu();
    else show_home();
    s_left_from = V_HOME;
}

static void destroy(void)
{
    s_left_from = s_body ? s_view : V_HOME;
    s_menu_y = (s_body && s_view == V_MENU && s_menu_sc) ? lv_obj_get_scroll_y(s_menu_sc) : 0;   /* vd mo Bo tu roi quay lai */
    s_menu_sc = NULL;
    load_ovl_close();
    timers_stop();
    berry_stop();
    dlg_close();
    s_body = NULL;
    s_score_lbl = s_level_lbl = s_on_status = s_grid = s_dl_lbl = s_list_spin = NULL;
    memset(s_life, 0, sizeof(s_life));
    s_dl_id[0] = 0;
    s_dl_fail_id[0] = 0;
    s_reset_dlg = false;
    s_del_dlg = false;
    free(s_inst);
    s_inst = NULL;
    s_ninst = 0;
    free(s_words);
    s_words = NULL;
    free(s_entries);
    s_entries = NULL;
    s_nw = s_nentries = 0;
}

static bool on_button(const fd_evt_button_t *b)
{
    if (s_gate_pair) return false;   /* cong Dang nhap: hanh vi chung nhu cac mo-dun hoc */
    if (b->action == FD_BTN_LONG_PRESS) {
        if (s_view == V_BERRY && !paused()) {
            int lp = ui_btn_user_pos(b->index);
            if (lp >= 2) { fd_berry_event(FD_BERRY_EV_HOLD, lp + 1); return true; }
        }
        return false;   /* giu Nut 1 = quay lai, giu Nut 2 = bang nhanh (ui_nav) */
    }
    int pos = ui_btn_user_pos(b->index);
    if (s_dlg) {
        if (s_reset_dlg && pos >= 0) {   /* Nut 4 = Xoa het, nut khac = Huy */
            s_reset_dlg = false;
            dlg_close();
            if (pos == 3) lv_async_call(reset_do_async, NULL);
        } else if (s_del_dlg && pos >= 0) {   /* 5.0.1 giong Dat lai: Nut 4 = Xoa, nut khac = Huy */
            s_del_dlg = false;
            dlg_close();
            if (pos == 3) lv_async_call(del_do_async, NULL);
        }
        return true;
    }
    if (pos < 0) return true;
    switch (s_view) {
    case V_BERRY:
        if (!paused()) {
            s_ai_act_tick = lv_tick_get();   /* 5.7.6: bam nut = co hoat dong */
            s_ai_parked = false;
            fd_berry_event(FD_BERRY_EV_BUTTON, pos + 1);
        }
        return true;
    case V_MENU:   /* 4.9.7: Nut 1 2 cuon len, Nut 3 4 cuon xuong; da o cuoi trang thi Nut 3 4 = Bat dau */
        if (s_menu_sc) {
            if (pos < 2) { lv_obj_scroll_by_bounded(s_menu_sc, 0, 80, LV_ANIM_ON); return true; }
            if (lv_obj_get_scroll_bottom(s_menu_sc) > 2) { lv_obj_scroll_by_bounded(s_menu_sc, 0, -80, LV_ANIM_ON); return true; }
        }
        start();
        return true;
    case V_HOME:
        if (pos == 3) reset_open();   /* Nut 4 = Dat lai; o tro choi chi cham (giong Home) */
        return true;
    case V_OVER: if (lv_tick_elaps(s_over_at) >= OVER_GUARD_MS) start(); return true;
    case V_MSG: if (s_pkg.direct) { show_home(); return true; } if (s_pkg.plain) show_plain_setup(); else show_menu(); return true;
    default: return true;   /* luoi, Cai dat, Ky luc: chi cham (giong Home) */
    }
}

static bool on_back(void)
{
    if (s_gate_pair) return false;
    if (s_load_ovl) { load_ovl_close(); return true; }
    if (s_dlg) { s_reset_dlg = false; s_del_dlg = false; dlg_close(); return true; }
    if (s_view == V_BERRY) {
        s_ai_act_tick = lv_tick_get();
        s_ai_parked = false;   /* 5.7.6 */
        if (fd_berry_hold_back()) { fd_berry_event(FD_BERRY_EV_BACK, 0); return true; }
        if (s_pkg.direct) return false;
        if (s_pkg.plain) { show_plain_setup(); return true; }
        quit_open();
        return true;
    }
    if (s_view == V_MENU) { s_menu_y = 0; return false; }
    if (s_view != V_HOME) {   /* 5.8.1: goi direct (loi script, ket thuc van) quay lai thi ve Home */
        if (s_pkg.direct) { show_home(); return true; }
        show_menu();
        return true;
    }
    return false;
}

static void on_swipe(int dir)
{
    if (s_view == V_BERRY && !paused()) {
        s_ai_act_tick = lv_tick_get();
        s_ai_parked = false;   /* 5.7.6 */
        fd_berry_event(FD_BERRY_EV_SWIPE, dir);
    }
}

const ui_screen_t g_scr_games = {
    .name = "games", .parent = FD_SCR_HOME, .build = build, .destroy = destroy,
    .on_button = on_button, .on_back = on_back, .on_swipe = on_swipe,
};
