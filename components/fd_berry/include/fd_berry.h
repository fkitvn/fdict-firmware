#pragma once
/* 4.9.0 May ao Berry cho tro choi tai ve (goi type "berry", components/fd_ota/fd_game.c).
 *
 * Mo hinh: VM chay trong task rieng (stack PSRAM), script KHONG goi LVGL. Script ve bang API `fd` -> ghi vao bang
 * doi tuong dung chung (toi da FD_BERRY_OBJ_MAX hop chu); man hinh (scr_game.c, task LVGL) moi khung goi fd_berry_sync
 * de lay doi tuong thay doi va ve. Nut / cham -> fd_berry_event -> hang doi -> goi ham script.
 *
 * Script dinh nghia (deu tuy chon): init(), tick(dt_ms), button(n) n = Nut 1..4 nguoi dung thay, tap(id).
 * API (module toan cuc `fd`):
 *   fd.W, fd.H, fd.side ("bottom" | "top" | "left" | "right" = phia cum nut)
 *   fd.count() so tu; fd.en(i), fd.vi(i) tu thu i (0..count-1)
 *   fd.text(id, s) | fd.box(id, x, y, w, h) (w, h = 0: vua chu) | fd.color(id, nen, chu) (0xRRGGBB, nen < 0 = trong suot)
 *   fd.font(id, 14 | 18 | 24 | 32) | fd.show(id, bool) | fd.clear()
 *   fd.hud(diem, mang, cap[, combo]) | fd.sound(0 sai, 1 dung, 2 bao thuc) | fd.say(tu_tieng_anh) | fd.over(diem[, so_dung, cap]) | fd.rand(n) | fd.ms()
 *   4.9.5 (moi tro choi, ke ca Hung tu dung san, la script Berry; hoat hinh va ve van la C):
 *   fd.style(id, vien_px, mau_vien, bo_goc, dem) | fd.measure(chu, font, rong_toi_da) -> [w, h] cua chu (px)
 *   fd.move(id, x, y, ms): C dich doi tuong tu vi tri hien tai toi (x, y) trong ms (tuyen tinh, moi khung man hinh),
 *     toi noi thi goi arrive(id) trong script | fd.stop(id): dung tai cho
 *   fd.opt(ten): "dir" "spd" "rep" (cai dat nguoi choi), "fall_ms" "min_ms" "every" "ramp_pct" "lives" (config goi)
 *   Dong ho fd.ms() va hoat hinh dung khi tam dung (hop thoai, bang nhanh).
 *   4.9.6: fd.ipa(i) phien am IPA cua tu i (kho tu may, "" neu khong co) | fd.sub(id, chu) dong phu nho duoi chu
 *     chinh (Noto 14, du glyph IPA). Firmware khong con tro choi dung san: moi tro choi la goi Berry tai tu may chu.
 *   5.1.0 do hoa: id 0..31. 5.6.1: id 0..39 (FD_BERRY_OBJ_MAX 40), ve theo thu tu id (id lon nam tren).
 *   5.6.1 fd.pie(id, do_mo, be_day): cung tron, 0 o 12 gio, chieu kim dong ho, do_mo 0..360.
 *     Mau nen la cung chua lap, fd.grad dat mau da lap. Hop chu trong suot khi la pie.
 *     fd.grad(id, mau2[, huong]) nen chuyen mau tu mau nen (fd.color) sang mau2; huong 1 doc (mac dinh), 2 ngang, 0 tat
 *     fd.style(..., bo_goc 255 = tron / hinh vien thuoc) | fd.opa(id, 0..255) do dac ca doi tuong
 *     fd.fx(id, kieu, ms): 1 no (phong to + mo dan roi an), 2 mo dan roi an, 3 hien dan, 4 rung ngang, 5 nhip (phong to nhe)
 *     fd.sway(id, bien_do_px, chu_ky_ms): lac ngang hinh sin (chi hien thi, x logic khong doi); 0 = tat
 *     fd.deco(id, mat_na): 1 vet sang (bong bong), 2 day treo duoi, 4 nut that duoi; ve bang C
 *     fd.burst(x, y, mau[, so_hat]) chum hat (toi da 16) bay toa ra roi roi, C tinh, khong ton bo nho script
 *     fd.pos(id) -> [x, y] vi tri hien tai cua doi tuong (ke ca khi dang fd.move)
 *   print(...) ra log.
 *   5.4.0 tinh nang tai ve (Nhai lai, scr_shadow.c) dung chung may ao nay:
 *     fd.font(id, 12) Noto 12 | fd.font(id, 24) Mont 24 (icon LV_SYMBOL_*) | fd.align(id, 0 giua | 1 trai | 2 trai mot dong co dau ...)
 *     fd.say_long(chu[, toc_do_pct]) doc doan dai (<= 2400 byte, 50..200%, mac dinh 100) | fd.say_stop() | fd.busy() dang doc / con hang doi
 *     fd.pass_count() | fd.pass_at(i) -> chu xem truoc | fd.pass_load(i) -> [[cau, nghia, ipa], ...] (doan da dong bo)
 *     fd.pref_get(k) | fd.pref_set(k, so) chi khoa trong danh sach cho phep (sh_vi, sh_ipa, sh_snd, sh_spd), luu NVS fd
 *     fd.session_begin(mod) | fd.event(kind) (chi "shadow") | fd.session_end() ghi phien hoc (man hinh ghi file)
 *     fd.tr(khoa) chuoi da dich cua firmware
 *     fd.roll_box(x, y, w, h) (h = 0 an) | fd.roll_clear() | fd.roll_add(chu, font, mau[, opa]) | fd.roll_run(est_ms[, silent])
 *       | fd.roll_focus(i, n[, est_ms[, silent]]): cau dang doc (C in dam, cuon deu theo cac moc)
 *       | fd.roll_mark(i, n, est_ms): them moc mot cau de cuon lien tuc
 *       | fd.roll_y(): khung chu cuon do C ve (cham dung, vuot tay, 3 giay tu cuon lai, khong nuot vuot mep)
 *     fd.hold_back(bool): true = vuot mep / giu Nut 1 goi back() trong script thay vi thoat man
 *     fd.awake(bool): true = dang mo thi khong tat man hinh. false = het gio cho nhu binh thuong.
 *       5.7.6: khong goi = het gio cho nhu binh thuong (truoc day khong goi = khong tat man).
 *       Voi goi FDict AI (direct), fd.awake(true) chi giu man sang khi phien AI dang mo.
 *     Lenh am thanh, phien hoc, ghi NVS xep hang, man hinh (task LVGL) thuc hien.
 *   5.7.0 goi "assistant" (scr_assistant.c, fd_assist): tro ly AI qua xiaozhi-esp32-server. Goi khac tra ve nil / false / 0.
 *     fd.ai_connect() -> bool (bat dong bo) | fd.ai_disconnect() | fd.ai_listen(bool) bat / tat mic (bat = cat loi dang noi)
 *     fd.ai_abort() cat cau tra loi | fd.ai_text(chu) hoi bang chu | fd.ai_level() muc mic 0..100
 *     fd.ai_state(): 0 tat, 1 dang ket noi, 2 san sang, 3 dang nghe, 4 dang nghi, 5 dang noi, 6 loi
 *     fd.ai_poll() -> [loai, chu] | nil: 1 nguoi dung noi, 2 tro ly noi, 3 cam xuc, 4 ma loi, 5 thong bao
 *     fd.ai_config(k): "name" "lang" (vi|en|fr) "mode" (manual|auto) "err" (wifi pair off cfg net server auth lost audio mem need_key)
 *       "ui" ngon ngu giao dien may. "web" URL goc web-app. "qr" = "1" neu firmware ve duoc QR.
 *       Chi dat co / hang doi: khong flash, NVS, LVGL trong task may ao.
 *     fd.qrcode(x, y, px, url) ve QR | fd.qr_hide() an QR.
 *   5.7.8 Video ngu canh (fd_video, goi Word Hunt): lop video 320x180 nam DUOI vung script (khong goi fd.bg de nhin thay).
 *     fd.video_search(tu) tim clip cau thoai | fd.video_play(i) tai + phat clip i | fd.video_pause() | fd.video_resume()
 *     fd.video_loop(bool) lap lai | fd.video_stop() dung + giai phong bo dem
 *     fd.video_state(): 0 nghi, 1 dang tim, 2 co clip, 3 dang tai, 4 dang phat, 5 tam dung, 6 het, 7 loi
 *     fd.video_count() so clip | fd.video_text(i) cau thoai | fd.video_title(i) ten video | fd.video_err() ma loi / nil
 *     5.7.10: fd.video_progress() % da tai clip (0..100), -1 = khong biet Content-Length
 *     Chi dat co / hang doi (task fd_video lo mang + giai ma). Firmware cu khong co cac ham nay.
 *   5.8.7 Video yeu thich (goi fav-video): phat tron video YouTube yeu thich cua tai khoan theo doan ~6 s (cung lop video,
 *     fd.video_pause / resume / stop / state / err / progress dung chung; resume khi het = phat lai tu dau):
 *     fd.video_fav_list() tai danh sach (state 1 -> 2 / 7) | fd.video_fav_count() | fd.video_fav_title(i) | fd.video_fav_channel(i)
 *     fd.video_fav_play(i[, doan]) | fd.video_fav_seek(+-n doan) | fd.video_fav_pos() / fd.video_fav_dur() ms (dur 0 = chua biet)
 *     fd.video_fav_seg() doan dang phat | fd.video_fav_segs() tong so doan | fd.video_fav_buffering() dang cho tai doan ke
 * Gioi han: bo nho 512 KB (PSRAM), moi lan goi ham script toi da FD_BERRY_FRAME_MS (init FD_BERRY_INIT_MS), qua han
 * -> loi timeout, tro choi dung lai va bao loi. Khong file, mang, os, sys. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FD_BERRY_OBJ_MAX   40   /* 5.6.1: 32 -> 40 (mat na uint64_t, id 0..39) */
#define FD_BERRY_TXT       96
#define FD_BERRY_SUB       64
#define FD_BERRY_MEM_CAP   (512 * 1024)
#define FD_BERRY_FRAME_MS  40
#define FD_BERRY_EVENT_MS  250
#define FD_BERRY_INIT_MS   4000
#define FD_BERRY_TICK_MS   33

typedef struct {
    const char *en;
    const char *vi;
    const char *ipa;            /* 4.9.6, co the rong */
    const char *wid;            /* 5.7.8 fd.wid / fd.result, co the rong */
} fd_berry_word_t;

/* 4.9.5: tuy chon cho script (fd.opt) */
typedef struct {
    int dir, spd, rep;                              /* cai dat nguoi choi */
    int fall_ms, min_ms, every, ramp_pct, lives;    /* config goi (hoac mac dinh) */
} fd_berry_opts_t;

/* Do kich thuoc chu (chay trong task VM; ham phai tu khoa LVGL, that bai thi tra false). */
typedef bool (*fd_berry_measure_fn)(const char *txt, int font, int maxw, int *w, int *h);

/* 5.4.0 du lieu tu man hinh chu (tinh nang tai ve). Ham chay trong task VM, phai an toan da luong. */
#define FD_BERRY_LINE_TXT 160
#define FD_BERRY_LINE_IPA 112
#define FD_BERRY_LINES    16
typedef struct {
    char text[FD_BERRY_LINE_TXT];
    char vi[FD_BERRY_LINE_TXT];
    char ipa[FD_BERRY_LINE_IPA];
} fd_berry_line_t;

/* 5.7.0 Tro ly AI (goi "assistant"): ham thuan C an toan goi tu task may ao (stack PSRAM): chi dat co / hang doi,
 * khong cham flash, NVS, LVGL. Man hinh chu (scr_assistant) noi vao fd_assist. NULL = goi khong co AI. */
typedef struct {
    bool (*connect)(void);
    void (*disconnect)(void);
    bool (*listen)(bool on);
    void (*abort)(void);
    bool (*text)(const char *s);
    int (*state)(void);
    int (*level)(void);
    bool (*poll)(int *kind, char *text, size_t cap);
    bool (*config)(const char *key, char *out, size_t cap);
    bool (*config_set)(const char *key, const char *val);   /* 5.7.2, co the NULL */
} fd_berry_ai_t;

/* 5.7.8 Video ngu canh (fd_video): ham thuan C an toan goi tu task may ao (chi dat co / hang doi). */
typedef struct {
    void (*search)(const char *word);
    void (*play)(int idx);
    void (*pause)(void);
    void (*resume)(void);
    void (*loop)(bool on);
    void (*stop)(void);
    int (*state)(void);
    int (*count)(void);
    bool (*text)(int idx, char *out, size_t cap);
    bool (*title)(int idx, char *out, size_t cap);
    bool (*err)(char *out, size_t cap);
    int (*progress)(void);   /* 5.7.10 fd.video_progress(), co the NULL */
    /* 5.8.7 Video yeu thich (fd_vfav_*), co the NULL */
    void (*fav_list)(void);
    int (*fav_count)(void);
    bool (*fav_title)(int idx, char *out, size_t cap);
    bool (*fav_channel)(int idx, char *out, size_t cap);
    void (*fav_play)(int idx, int seg);
    void (*fav_seek)(int delta);
    uint32_t (*fav_pos_ms)(void);
    uint32_t (*fav_dur_ms)(void);
    int (*fav_seg)(void);
    int (*fav_segs)(void);
    bool (*fav_buffering)(void);
} fd_berry_video_t;

typedef struct {
    const char *(*tr)(const char *key);
    int (*pass_count)(void);
    bool (*pass_at)(int i, char *out, size_t n);
    int (*pass_load)(int i, fd_berry_line_t *out, int cap);
    const fd_berry_ai_t *ai;    /* 5.7.0, NULL = khong co tro ly AI */
    const fd_berry_video_t *video;   /* 5.7.8, NULL = khong co video ngu canh */
    /* 5.7.8 Word Hunt: Bo tu dang chon (fd.deck_mode / fd.deck_nsel) + nho lua chon man thiet lap khi mo man Bo tu */
    int (*deck_mode)(void);
    int (*deck_nsel)(void);
    int (*setup_get)(void);
    void (*setup_set)(int v);
} fd_berry_host_t;

typedef struct {
    char *script;               /* PSRAM, fd_berry nhan quyen so huu (free khi dung) */
    size_t len;
    const fd_berry_word_t *words;   /* chi doc; nguoi goi giu den khi fd_berry_stop xong */
    int nwords;
    int w, h;
    const char *side;
    fd_berry_opts_t opts;
    fd_berry_measure_fn measure;
    const fd_berry_host_t *host;    /* 5.4.0, NULL = tro choi */
    bool need_init;                 /* 5.4.0: thieu init() -> loi no_init */
} fd_berry_cfg_t;

typedef struct {
    bool used, vis;
    int16_t x, y, w, h;
    int32_t bg, fg;             /* bg < 0 = trong suot */
    uint8_t font;               /* 14, 18, 32 */
    uint8_t bw, radius, pad;    /* 4.9.5: vien (px), bo goc, dem trong */
    int32_t bc;                 /* mau vien */
    char txt[FD_BERRY_TXT];
    char sub[FD_BERRY_SUB];     /* 4.9.6 dong phu (IPA) */
    /* 5.1.0 */
    int32_t bg2;                /* mau thu 2 cua nen chuyen mau */
    uint8_t grad;               /* 0 tat, 1 doc, 2 ngang */
    uint8_t opa;                /* do dac script dat */
    uint8_t deco;               /* bit 1 vet sang, 2 day, 4 nut */
    uint8_t opa_now;            /* do dac thuc te (opa x hieu ung) */
    int16_t ox;                 /* lech ngang hien thi (sway, rung) */
    uint16_t scale;             /* 256 = 100 % */
    uint8_t align;              /* 5.4.0: 0 giua, 1 trai, 2 trai mot dong */
    /* 5.6.1 fd.pie: cung tron lap day. bg = nen ca vong, bg2 = mau da lap. */
    uint8_t pie;
    uint8_t pie_w;
    uint16_t pie_span;
} fd_berry_obj_t;

#define FD_BERRY_BURST_Q 4
typedef struct { int16_t x, y; int32_t color; uint8_t n; } fd_berry_burst_t;

typedef enum { FD_BERRY_IDLE = 0, FD_BERRY_RUNNING, FD_BERRY_OVER, FD_BERRY_ERROR } fd_berry_state_t;

typedef struct {
    fd_berry_state_t state;
    bool hud_dirty;
    int score, lives, level, combo;
    int sound;                  /* -1 khong, 0 sai, 1 dung */
    int8_t wake;                /* 0 chua goi fd.awake (5.7.6: cho man tat), 1 giu sang, 2 cho man tat */
    char say[48];
    int over_score, over_right, over_level;   /* over_right < 0 = khong co */
    char err[96];
    uint8_t nburst;             /* 5.1.0 fd.burst cho tu lan sync truoc */
    fd_berry_burst_t burst[FD_BERRY_BURST_Q];
    bool bg_dirty;              /* 5.7.2 fd.bg */
    int32_t bg_color;
    bool qr_dirty;              /* fd.qrcode */
    bool qr_vis;
    int16_t qr_x, qr_y, qr_px;
    char qr_url[96];
} fd_berry_misc_t;

typedef enum { FD_BERRY_EV_BUTTON = 1, FD_BERRY_EV_TAP, FD_BERRY_EV_BACK, FD_BERRY_EV_DRAG, FD_BERRY_EV_HOLD, FD_BERRY_EV_SWIPE, FD_BERRY_EV_PAN } fd_berry_ev_t;

/* 5.4.0 lenh cho man hinh (task LVGL) */
typedef enum {
    FD_BERRY_CMD_SAY_LONG = 1, FD_BERRY_CMD_SAY_STOP, FD_BERRY_CMD_SESS_BEGIN, FD_BERRY_CMD_EVENT, FD_BERRY_CMD_SESS_END,
    FD_BERRY_CMD_REMOVE, FD_BERRY_CMD_LEAVE,
    FD_BERRY_CMD_DECK, FD_BERRY_CMD_RESULT,   /* 5.7.8 Word Hunt: mo man Bo tu; ghi ket qua "<i>:<0|1>" */
} fd_berry_cmd_type_t;
typedef struct { uint8_t type; char arg[16]; } fd_berry_cmd_t;
#define FD_BERRY_LONG_MAX 2400
#define FD_BERRY_ROLL_MAX 48
#define FD_BERRY_MARK_MAX 16
typedef struct { char txt[FD_BERRY_LINE_TXT]; uint8_t font, opa; int32_t color; } fd_berry_roll_item_t;
typedef struct { int16_t i, n; int32_t est; } fd_berry_roll_mark_t;
typedef struct {
    uint32_t ver, run_seq, focus_seq;
    int32_t est_ms, focus_est;
    int16_t x, y, w, h, focus_i, focus_n;
    int n;
    bool silent;
} fd_berry_roll_t;

bool fd_berry_start(const fd_berry_cfg_t *cfg);
/* Dung VM (cho toi da ~500 ms). Goi duoc nhieu lan. */
void fd_berry_stop(void);
void fd_berry_event(fd_berry_ev_t type, int arg);
/* Keo tren mot hop: goi drag(id, x), x theo khung Berry. Cac buoc ke lien tiep duoc gop. */
void fd_berry_drag(int id, int x);
/* 5.7.2: vuot doc/ngang tren vung choi -> pan(x, y); cac buoc ke lien tiep duoc gop. */
void fd_berry_pan(int x, int y);
void fd_berry_pause(bool paused);
/* Lay doi tuong thay doi tu lan truoc (out[FD_BERRY_OBJ_MAX], tra mat na bit) va trang thai chung (xoa co sound / say / hud). */
uint64_t fd_berry_sync(fd_berry_obj_t *out, fd_berry_misc_t *misc);
size_t fd_berry_mem_used(void);
/* 5.4.0 (goi tu task LVGL) */
bool fd_berry_cmd_take(fd_berry_cmd_t *out);
size_t fd_berry_long_text(char *out, size_t cap);   /* lay doan say_long dang cho (xoa co cho) */
void fd_berry_set_busy(bool busy);
void fd_berry_pref_flush(void);                     /* ghi NVS cac pref vua doi */
void fd_berry_roll_get(fd_berry_roll_t *out);
int fd_berry_roll_items(fd_berry_roll_item_t *out, int cap);
int fd_berry_roll_marks(fd_berry_roll_mark_t *out, int cap);
void fd_berry_roll_set_y(int y);
bool fd_berry_hold_back(void);
/* 4.9.5 do dac: thoi gian goi ham script (us) va bo nho dinh cua van gan nhat. */
typedef struct { uint32_t calls, max_us, avg_us; size_t peak_mem; } fd_berry_perf_t;
void fd_berry_perf(fd_berry_perf_t *out);

#ifdef __cplusplus
}
#endif
