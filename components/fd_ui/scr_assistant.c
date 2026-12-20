/* 5.7.0 Tro ly AI: man hinh GIAO TIEP toi gian, KHONG nut, KHONG Berry. Nen DEN, chi co DOI MAT trang (hinh hat de / la)
 * co con nguoi den + diem sang, va MOT cai MIENG trang ben duoi de the hien cam xuc / trang thai. Khong emoji, khong
 * bong chat. Chu (STT cua nguoi dung / cau tra loi cua AI) chi hien khi bat "Hien chu" o man Thiet lap tro ly
 * (NVS fd/ai_show_text, mac dinh TAT): toi da 2 dong, mau xam nhat, o day man.
 * Ve bang LVGL thuan (khong bitmap): mat = vung ve rieng (LV_EVENT_DRAW_MAIN) quet theo cot, ria co khu rang cua; con nguoi
 * va diem sang la lv_obj tron; mieng = duong cong / hinh chu nhat bo tron / vong. Bieu cam = bang bieu thuc (expr_t):
 * do mo, nghieng, mi tren, mi duoi, nhin; cac tham so duoc noi tiep (lerp) moi tick 40 ms nen doi cam xuc muot, khong nhay.
 * Chi dieu khien bang vuot: vuot mep trai/phai = quay lai (ui_nav), vuot sang TRAI o giua man = mo thiet lap
 * (FD_SCR_ASSIST_SETUP). Vao man: tu goi fd_assist_connect (phien WebSocket + am thanh o task rieng cua fd_assist); roi man
 * (quay lai / vuot / Home / xoay / ngu): fd_assist_disconnect. Che do Lien tuc (auto): tu nghe lai sau moi cau. Che do Nhan
 * giu (manual): nut cung bam 1 lan = bat dau noi, bam lai = gui. Nut cung khi dang tra loi = ngat loi.
 * Cham vao mat de tuong tac (lop PHU tam thoi, khong doi phien fd_assist): cham nhe = phan ung vui ~1-1.5 s (cuoi ^ ^ / nhay mat /
 * cuoi to, ngau nhien), con nguoi lien theo diem cham; giu / keo = con nguoi theo ngon tay, tha = ve giua; cham >= 4 lan trong 2 s =
 * chong mat (con nguoi xoay) hoac cau gat (mi sa xeo) ~1.5 s roi nghi 2 s; mat dang ngu -> cham de danh thuc (nhay mat ngac nhien).
 * Cham xu ly tren s_body (da clickable tu truoc): chi la tap neu di chuyen < 10 px va nha tay duoc phat su kien; vuot mep / giua man
 * do ui_nav quyet o muc indev (touch_read_wrap) va khong doi: khi do RELEASED bi chan / PRESS_LOST -> khong bao gio tinh la tap.
 * Moi cap nhat UI chay trong lv_timer cua LVGL (events_pump / tick_cb) va callback su kien LVGL => dung luong LVGL; timer bi xoa trong destroy. */
#include <math.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "fd_assist.h"
#include "fd_display.h"
#include "fd_fonts.h"
#include "fd_ota.h"
#include "ui_priv.h"

static const char *TAG = "assistant";

#define TICK_MS     40
#define MS2T(ms)    ((ms) / TICK_MS)
#define RETRY_TICKS MS2T(12000)   /* tu ket noi lai sau loi (khong co nut Thu lai) */
#define LISTEN_IDLE_TICKS MS2T(480)   /* auto: nhan roi >= ~0.5 s thi yeu cau nghe tiep */
#define NEUTRAL_TICKS MS2T(800)       /* san sang nhung chua noi: mat binh thuong -> buon ngu (-> nham mat) */
#define CLOSE_TICKS   MS2T(7000)
#define NOTE_TICKS    MS2T(4000)
#define PARK_TICKS    MS2T(90000)    /* khong ai cham / noi ~90 s (may chu tu cat o 120 s): dong phien, de man hinh tu tat */
#define TXT_MUTED     0x9CA3AF        /* xam nhat, doc duoc tren nen den */
#define EW_MAX        128

typedef enum { MK_LINE = 0, MK_OPEN, MK_RING } mk_t;
typedef enum { EMO_NONE = 0, EMO_HAPPY, EMO_LAUGH, EMO_SAD, EMO_ANGRY, EMO_SURPRISE, EMO_THINK, EMO_SLEEPY, EMO_WINK, EMO_COOL, EMO_N } emo_t;
typedef enum {
    EX_NEUTRAL = 0, EX_DROWSY, EX_CLOSED, EX_CONNECT, EX_THINK, EX_LISTEN, EX_SPEAK, EX_ERROR,
    EX_HAPPY, EX_LAUGH, EX_SAD, EX_ANGRY, EX_SURPRISE, EX_CONFUSED, EX_SLEEPY, EX_WINK, EX_COOL,
    EX_GIGGLE, EX_DIZZY, EX_ANNOY, EX_N
} ex_t;

/* Mat: open = do mo (1 = het co), tilt = nghieng (>0: goc ngoai nhon len -> nghiem), cut/slope = mi tren cat (slope>0: phia
 * mui sa xuong = gian; <0: phia ngoai sa = buon), lift = mi duoi nang len (0.8 ~ mat cuoi ^ ^), pr = ti le con nguoi.
 * Mat phai = mat trai + (r_open, r_cut, r_lift) (nhay mat / nhin hoai nghi). Mieng: mk, mw (ti le EW), smile (-1 buon .. 1 cuoi), mh (mo 0..1). */
typedef struct {
    float open, tilt, cut, slope, lift, pr;
    float gx, gy;
    float r_open, r_cut, r_lift;
    uint8_t mk;
    float mw, smile, mh;
    bool xeyes;
} expr_t;

static const expr_t EX[EX_N] = {
    /*            open  tilt   cut  slope  lift   pr    gx    gy   ro    rc    rl   mouth   mw   smile  mh  x */
    [EX_NEUTRAL] = {1.00f, .10f, .00f, .00f, .00f, 1.00f, 0, 0,    0, 0, 0, MK_LINE, .26f,  .15f, 0, false},   /* nhu anh mau: hoi nghiem */
    [EX_DROWSY]  = {.78f, .00f, .20f, -.08f, .00f, .85f, 0, .25f,  0, 0, 0, MK_LINE, .22f,  .10f, 0, false},   /* mi sa, nhin xuong */
    [EX_CLOSED]  = {.09f, .00f, .00f, .00f, .00f, .00f, 0, 0,      0, 0, 0, MK_LINE, .20f,  .20f, 0, false},   /* nham mat ngu */
    [EX_CONNECT] = {1.00f, .06f, .00f, .00f, .00f, 1.00f, 0, 0,    0, 0, 0, MK_LINE, .30f,  .00f, 0, false},   /* nhin quanh (gx quet) */
    [EX_THINK]   = {.64f, .14f, .10f, .22f, .10f, .80f, 0, -.40f,  0, 0, 0, MK_LINE, .18f, -.12f, 0, false},   /* nheo mat, liec len */
    [EX_LISTEN]  = {1.00f, .02f, .00f, .00f, .00f, 1.08f, 0, 0,    0, 0, 0, MK_LINE, .30f,  .35f, 0, false},   /* mo to, cuoi nhe */
    [EX_SPEAK]   = {1.00f, .06f, .00f, .00f, .06f, 1.00f, 0, 0,    0, 0, 0, MK_OPEN, .34f,  .10f, .50f, false}, /* mieng mo dong */
    [EX_ERROR]   = {1.00f, .00f, .00f, .00f, .00f, .00f, 0, 0,     0, 0, 0, MK_LINE, .30f,  .00f, 0, true},    /* mat X, mieng phang */
    [EX_HAPPY]   = {.90f, .00f, .00f, .00f, .80f, .00f, 0, 0,      0, 0, 0, MK_OPEN, .46f,  .60f, .50f, false},
    [EX_LAUGH]   = {1.00f, .00f, .00f, .00f, .85f, .00f, 0, 0,     0, 0, 0, MK_OPEN, .52f,  .70f, .90f, false},
    [EX_SAD]     = {.88f, -.16f, .12f, -.30f, .00f, .90f, 0, .35f, 0, 0, 0, MK_OPEN, .20f, -.60f, .25f, false},
    [EX_ANGRY]   = {.86f, .26f, .24f, .65f, .00f, .85f, 0, 0,      0, 0, 0, MK_OPEN, .30f, -.50f, .35f, false},
    [EX_SURPRISE]= {1.10f, -.04f, .00f, .00f, .00f, .62f, 0, 0,    0, 0, 0, MK_RING, .00f,  .00f, .60f, false},
    [EX_CONFUSED]= {.95f, .08f, .04f, .30f, .00f, .90f, .30f, -.30f, -.25f, .20f, .05f, MK_OPEN, .26f, -.20f, .35f, false},
    [EX_SLEEPY]  = {.60f, .00f, .25f, -.05f, .00f, .80f, 0, .25f,  0, 0, 0, MK_OPEN, .24f,  .00f, .30f, false},
    [EX_WINK]    = {1.00f, .04f, .00f, .00f, .00f, 1.00f, 0, 0,    0, 0, .80f, MK_OPEN, .40f, .50f, .50f, false},
    [EX_COOL]    = {.85f, .02f, .30f, .00f, .00f, .90f, 0, 0,      0, 0, 0, MK_OPEN, .36f,  .30f, .40f, false},
    /* phan ung khi cham (lop phu) */
    [EX_GIGGLE]  = {.92f, .00f, .00f, .00f, .75f, .00f, 0, 0,      0, 0, 0, MK_OPEN, .30f,  .60f, .35f, false},   /* cuoi khuc khich ^ ^ */
    [EX_DIZZY]   = {.92f, .00f, .00f, .00f, .00f, .80f, 0, 0,      0, 0, 0, MK_LINE, .28f,  .00f, 0, false},      /* chong mat: con nguoi xoay, mieng luon */
    [EX_ANNOY]   = {.80f, .16f, .30f, .35f, .00f, .85f, 0, 0,      0, 0, 0, MK_LINE, .26f, -.35f, 0, false},      /* cau gat: mi sa xeo, nhin di cho khac */
};

typedef struct { float open, tilt, cut, slope, lift, pr; } eyep_t;
typedef struct { int16_t v[2][6]; int16_t gx, gy; uint8_t x; uint8_t pad; } eq_t;
typedef struct { int16_t mw, smile, mh; uint8_t mk, pad; } mq_t;

static lv_obj_t *s_body, *s_eye[2], *s_pup[2], *s_hl[2], *s_mouth, *s_txt;
static lv_timer_t *s_tmr;
static uint32_t s_ph, s_note_until, s_gz_next, s_blk_next;
static int s_ew, s_eh, s_mg, s_mwid, s_mhgt, s_lw;   /* hinh hoc (px) */
static int s_idle_n, s_retry_n, s_blk_i;
static uint32_t s_act_ph;   /* tick hoat dong cuoi cua nguoi dung (cham, nut, noi) */
static bool s_parked;       /* da dong phien vi roi / tat man: khong tu ket noi lai cho toi khi nguoi dung cham hoac bam */
static int s_sleep_n;   /* dem tick o IDLE (am sau khi danh thuc: giu mat tinh lau hon) */
static int s_last_st = -1;   /* debug: trang thai fd_assist lan truoc (log chuyen trang thai) */
static int s_lv, s_emo, s_ex_prev = -1;
static bool s_gate, s_manual, s_show_text, s_xmode;
/* cham mat */
#define TAP_SLOP_PX 10          /* di chuyen < 10 px moi la tap (khop FD_SWIPE_TAP_SLOP_PX cua ui_nav) */
#define TAP_MAX_TICKS MS2T(700) /* giu lau hon -> la giu / keo, khong phai tap */
#define MULTI_TAPS  4           /* >= 4 tap trong 2 s -> chong mat / cau gat */
static bool s_td, s_tmoved, s_flip, s_rx_big;
static int s_tx0, s_ty0, s_rx = -1, s_last_rk = -1, s_ntap;
static int s_hx1, s_hy1, s_hx2, s_hy2, s_hcx, s_hcy;   /* vung cham = hop bao quanh mat + mieng; tam mat */
static uint32_t s_td_t0, s_td_last, s_rx_from, s_wake_until, s_rx_until, s_glance_until, s_cool_until, s_taps[MULTI_TAPS];
static float s_tg_x, s_tg_y;
static float s_prof[EW_MAX];
static eyep_t s_cur[2], s_eff[2];
static float s_gx, s_gy, s_gz_x, s_gz_y, s_mw, s_smile, s_mh, s_mh_rnd;
static uint8_t s_mk;
static eq_t s_eq;
static mq_t s_mq;
static char s_sub[FD_AI_TEXT_MAX], s_note[40], s_capb[48];   /* s_sub: STT hoac cau AI dang doc (chi dung khi bat Hien chu) */

static bool ui_en(void) { return fd_i18n_get_lang() != FD_LANG_VI; }
#define TT(vi, en) (ui_en() ? (en) : (vi))
#define T3(vi, en, fr) (fd_i18n_get_lang() == FD_LANG_VI ? (vi) : (fd_i18n_get_lang() == FD_LANG_FR ? (fr) : (en)))

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static float trig(int deg) { return (float)lv_trigo_sin((int16_t)(((deg % 360) + 360) % 360)) / 32768.f; }

/* ---------- hinh hoc mat: bien tren / duoi tai cot x (toa do cuc bo trong vung ve cua mat) ---------- */
static void eye_edges(const eyep_t *p, int side, int x, float *yt, float *yb)
{
    float t = ((float)x + .5f) / (float)s_ew * 2.f - 1.f;
    float u = side ? -t : t;   /* +1 = goc trong (gan mui), -1 = goc ngoai */
    float eh = (float)s_eh, cy = (float)s_mg + eh * .5f;
    float a = eh * .5f * p->open;
    float pf = s_prof[clampi(x, 0, s_ew - 1)];
    float dy = p->tilt * eh * u + p->lift * a * .8f;   /* nghieng + ha mat cuoi xuong giua vung */
    float top = cy - a * pf + dy;
    float bot = cy + a * (1.f - 2.f * p->lift) * pf + dy;
    float lid = cy - eh * .5f + p->cut * eh + p->slope * eh * .5f * u + p->tilt * eh * u;   /* mi tren cat xien */
    if (top < lid) top = lid;
    *yt = top;
    *yb = bot;
}

static const float COS8[8] = {1.f, .7071f, 0.f, -.7071f, -1.f, -.7071f, 0.f, .7071f};
static const float SIN8[8] = {0.f, .7071f, 1.f, .7071f, 0.f, -.7071f, -1.f, -.7071f};

/* Con nguoi tron: thu nho cho vua long mat (nhin, mi, nhay); false = khong con cho (mat nham / cuoi). */
static bool pupil_fit(const eyep_t *p, int side, float *ox, float *oy, float *orad)
{
    if (s_xmode || p->lift > .3f || p->pr < .05f) return false;
    float eh = (float)s_eh;
    float r0 = p->pr * eh * .31f;
    float cx = (float)s_ew * .5f + s_gx * (float)s_ew * .13f;
    float yt, yb;
    eye_edges(p, side, clampi((int)cx, 0, s_ew - 1), &yt, &yb);
    if (yb - yt < 12.f) return false;
    float cyp = (yt + yb) * .5f + s_gy * eh * .15f;
    for (float r = r0; r >= 5.f; r -= 1.5f) {
        bool ok = true;
        for (int k = 0; k < 8 && ok; k++) {
            float px = cx + r * COS8[k], py = cyp + r * SIN8[k];
            eye_edges(p, side, clampi((int)lroundf(px), 0, s_ew - 1), &yt, &yb);
            if (py < yt + 2.f || py > yb - 2.f) ok = false;
        }
        if (ok) { *ox = cx; *oy = cyp; *orad = r; return true; }
    }
    return false;
}

static void pupils_layout(void)
{
    for (int i = 0; i < 2; i++) {
        float x, y, r;
        bool ok = pupil_fit(&s_eff[i], i, &x, &y, &r);
        if (!ok) {
            lv_obj_set_hidden(s_pup[i], true);
            continue;
        }
        int d = (int)lroundf(r * 2.f);
        lv_obj_set_hidden(s_pup[i], false);
        lv_obj_set_size(s_pup[i], d, d);
        lv_obj_set_pos(s_pup[i], (int)lroundf(x - r), (int)lroundf(y - r));
        int hs = LV_MAX(4, d * 28 / 100);
        bool showh = d >= 16;
        lv_obj_set_hidden(s_hl[i], !showh);
        if (showh) {
            lv_obj_set_size(s_hl[i], hs, hs);
            lv_obj_set_pos(s_hl[i], d * 24 / 100, d * 20 / 100);
        }
    }
}

/* ---------- ve ---------- */
static void fillc(lv_layer_t *layer, const lv_draw_fill_dsc_t *d, const lv_area_t *a)   /* bo qua o nam ngoai vung can ve lai */
{
    if (a->y2 < layer->_clip_area.y1 || a->y1 > layer->_clip_area.y2) return;
    lv_draw_fill(layer, d, a);
}

static void eye_draw_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    int side = (int)(intptr_t)lv_event_get_user_data(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    int oh = s_eh + 2 * s_mg;
    if (s_xmode) {   /* loi: mat dau X */
        float cx = (float)c.x1 + (float)s_ew * .5f, cy = (float)c.y1 + (float)s_mg + (float)s_eh * .5f, k = (float)s_eh * .26f;
        lv_draw_line_dsc_t l;
        lv_draw_line_dsc_init(&l);
        l.color = lv_color_white();
        l.width = s_lw + 3;
        l.round_start = 1;
        l.round_end = 1;
        l.p1.x = (int32_t)(cx - k); l.p1.y = (int32_t)(cy - k); l.p2.x = (int32_t)(cx + k); l.p2.y = (int32_t)(cy + k);
        lv_draw_line(layer, &l);
        l.p1.x = (int32_t)(cx - k); l.p1.y = (int32_t)(cy + k); l.p2.x = (int32_t)(cx + k); l.p2.y = (int32_t)(cy - k);
        lv_draw_line(layer, &l);
        return;
    }
    const eyep_t *p = &s_eff[side];
    lv_draw_fill_dsc_t d;
    lv_draw_fill_dsc_init(&d);
    d.color = lv_color_white();
    int x0 = LV_MAX(0, layer->_clip_area.x1 - c.x1), x1 = LV_MIN(s_ew - 1, layer->_clip_area.x2 - c.x1);
    for (int x = x0; x <= x1; x++) {   /* quet theo cot: vi bien thoai nen sai so < 1 px; rang cua = do phu ria */
        float yt, yb;
        eye_edges(p, side, x, &yt, &yb);
        yt = clampf(yt, 0.f, (float)oh);
        yb = clampf(yb, 0.f, (float)oh);
        if (yb - yt < .08f) continue;
        lv_area_t a;
        a.x1 = a.x2 = c.x1 + x;
        int it = (int)ceilf(yt), ib = (int)floorf(yb);
        if (ib < it) {   /* mong hon 1 px: mot diem anh voi do phu tuong ung */
            d.opa = (lv_opa_t)clampi((int)((yb - yt) * 255.f), 0, 255);
            a.y1 = a.y2 = c.y1 + (int)floorf(yt);
            fillc(layer, &d, &a);
            continue;
        }
        d.opa = LV_OPA_COVER;
        if (ib > it) {
            a.y1 = c.y1 + it;
            a.y2 = c.y1 + ib - 1;
            fillc(layer, &d, &a);
        }
        float ft = (float)it - yt, fb = yb - (float)ib;
        if (ft > .06f && it > 0) {
            d.opa = (lv_opa_t)clampi((int)(ft * 255.f), 0, 255);
            a.y1 = a.y2 = c.y1 + it - 1;
            fillc(layer, &d, &a);
        }
        if (fb > .06f && ib < oh) {
            d.opa = (lv_opa_t)clampi((int)(fb * 255.f), 0, 255);
            a.y1 = a.y2 = c.y1 + ib;
            fillc(layer, &d, &a);
        }
    }
}

static void mouth_draw_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t c;
    lv_obj_get_coords(o, &c);
    float cx = (float)c.x1 + (float)s_mwid * .5f, cy = (float)c.y1 + (float)s_mhgt * .5f;
    if (s_mk == MK_LINE) {   /* duong phang (smile ~ 0) / cung cuoi / cung buon: parabol, 10 doan tron dau */
        float hw = s_mw * (float)s_ew * .5f, dd = s_smile * (float)s_ew * .12f, ye = cy - dd * .5f;
        lv_draw_line_dsc_t l;
        lv_draw_line_dsc_init(&l);
        l.color = lv_color_white();
        l.width = s_lw;
        l.round_start = 1;
        l.round_end = 1;
        const int n = 10;
        for (int i = 0; i < n; i++) {
            float s0 = -1.f + 2.f * (float)i / n, s1 = -1.f + 2.f * (float)(i + 1) / n;
            l.p1.x = (int32_t)lroundf(cx + hw * s0);
            l.p1.y = (int32_t)lroundf(ye + dd * (1.f - s0 * s0));
            l.p2.x = (int32_t)lroundf(cx + hw * s1);
            l.p2.y = (int32_t)lroundf(ye + dd * (1.f - s1 * s1));
            lv_draw_line(layer, &l);
        }
    } else if (s_mk == MK_OPEN) {   /* mieng mo (dang noi): vien thuoc trang, cao theo s_mh */
        int w = (int)(s_mw * (float)s_ew), h = 6 + (int)(s_mh * (float)(s_mhgt - 12));
        w = LV_MAX(w, 8);
        lv_draw_rect_dsc_t r;
        lv_draw_rect_dsc_init(&r);
        r.bg_color = lv_color_white();
        r.bg_opa = LV_OPA_COVER;
        r.radius = LV_MIN(h, w) / 2;
        lv_area_t a = {(int32_t)cx - w / 2, (int32_t)cy - h / 2, (int32_t)cx - w / 2 + w - 1, (int32_t)cy - h / 2 + h - 1};
        lv_draw_rect(layer, &r, &a);
    } else {   /* ngac nhien: vong tron "o" */
        int w = (int)((.20f + .08f * s_mh) * (float)s_ew), h = (int)((.24f + .10f * s_mh) * (float)s_ew);
        h = LV_MIN(h, s_mhgt - 2);
        lv_draw_rect_dsc_t r;
        lv_draw_rect_dsc_init(&r);
        r.bg_opa = LV_OPA_TRANSP;
        r.border_color = lv_color_white();
        r.border_width = s_lw;
        r.border_opa = LV_OPA_COVER;
        r.radius = LV_RADIUS_CIRCLE;
        lv_area_t a = {(int32_t)cx - w / 2, (int32_t)cy - h / 2, (int32_t)cx - w / 2 + w - 1, (int32_t)cy - h / 2 + h - 1};
        lv_draw_rect(layer, &r, &a);
    }
}

static void face_forget(void)
{
    if (s_tmr) { lv_timer_delete(s_tmr); s_tmr = NULL; }
    s_mouth = s_txt = NULL;
    memset(s_eye, 0, sizeof(s_eye));
    memset(s_pup, 0, sizeof(s_pup));
    memset(s_hl, 0, sizeof(s_hl));
}

/* ---------- anh xa trang thai / cam xuc -> bieu thuc ---------- */
static int emo_of(const char *s)
{
    static const struct { const char *n; uint8_t e; } M[] = {
        {"happy", EMO_HAPPY}, {"delicious", EMO_HAPPY}, {"loving", EMO_HAPPY}, {"kissy", EMO_HAPPY}, {"relaxed", EMO_HAPPY},
        {"laughing", EMO_LAUGH}, {"funny", EMO_LAUGH}, {"silly", EMO_LAUGH},
        {"sad", EMO_SAD}, {"crying", EMO_SAD}, {"embarrassed", EMO_SAD},
        {"angry", EMO_ANGRY}, {"surprised", EMO_SURPRISE}, {"shocked", EMO_SURPRISE},
        {"thinking", EMO_THINK}, {"confused", EMO_THINK}, {"sleepy", EMO_SLEEPY}, {"winking", EMO_WINK},
        {"cool", EMO_COOL}, {"confident", EMO_COOL}, {"neutral", EMO_NONE},
    };
    for (size_t i = 0; i < sizeof(M) / sizeof(M[0]); i++) if (!strcasecmp(s, M[i].n)) return M[i].e;
    return EMO_NONE;   /* khong biet -> mat binh thuong khi noi */
}

static ex_t ex_pick(fd_ai_state_t st)
{
    switch (st) {
    case FD_AI_LISTENING: return EX_LISTEN;
    case FD_AI_CONNECTING: return EX_CONNECT;
    case FD_AI_THINKING: return EX_THINK;
    case FD_AI_ERROR: return EX_ERROR;
    case FD_AI_SPEAKING: {
        static const uint8_t EM[EMO_N] = {EX_SPEAK, EX_HAPPY, EX_LAUGH, EX_SAD, EX_ANGRY, EX_SURPRISE, EX_CONFUSED, EX_SLEEPY, EX_WINK, EX_COOL};
        return (ex_t)EM[s_emo];
    }
    default:   /* OFF / IDLE: binh thuong -> buon ngu -> nham mat */
        if (s_sleep_n < NEUTRAL_TICKS) return EX_NEUTRAL;
        return s_sleep_n < CLOSE_TICKS ? EX_DROWSY : EX_CLOSED;
    }
}

static void set_txt(lv_obj_t *l, const char *t)
{
    if (l && strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}

static const char *err_text(const char *code)
{
    if (!strcmp(code, "wifi")) return TT("Ch\u01b0a c\u00f3 Wi-Fi", "No Wi-Fi");
    if (!strcmp(code, "pair")) return TT("Ch\u01b0a gh\u00e9p thi\u1ebft b\u1ecb", "Device not paired");
    if (!strcmp(code, "net")) return TT("L\u1ed7i m\u1ea1ng", "Network error");
    if (!strcmp(code, "server")) return TT("M\u00e1y ch\u1ee7 l\u1ed7i", "Server error");
    if (!strcmp(code, "auth")) return TT("L\u1ed7i x\u00e1c th\u1ef1c", "Auth error");
    if (!strcmp(code, "cfg")) return TT("Ch\u01b0a c\u1ea5u h\u00ecnh AI", "AI not configured");
    if (!strcmp(code, "mem")) return TT("Thi\u1ebfu b\u1ed9 nh\u1edb", "Out of memory");
    if (!strcmp(code, "audio")) return TT("L\u1ed7i \u00e2m thanh", "Audio error");
    if (!strcmp(code, "off")) return T3("FDict AI \u0111ang t\u1eaft", "FDict AI is off", "FDict AI est \u00e9teint");
    if (!strcmp(code, "lost")) return TT("M\u1ea5t k\u1ebft n\u1ed1i", "Connection lost");
    if (!strcmp(code, "timeout")) return TT("H\u1ebft th\u1eddi gian ch\u1edd", "Timed out");
    if (!strncmp(code, "quota", 5) && (code[5] == 0 || code[5] == ':')) {
        static char qb[192];
        int sec = code[5] == ':' ? atoi(code + 6) : 0;
        const char *base = T3("B\u1ea1n \u0111\u00e3 \u0111\u1ea1t t\u1edbi gi\u1edbi h\u1ea1n s\u1eed d\u1ee5ng AI c\u1ee7a Google AI Studio",
                              "You have reached your Google AI Studio usage limit",
                              "Vous avez atteint votre limite d'utilisation de Google AI Studio");
        if (sec <= 0) {
            snprintf(qb, sizeof(qb), "%s. %s", base,
                     T3("Th\u1eed l\u1ea1i v\u00e0o th\u1eddi \u0111i\u1ec3m kh\u00e1c", "Try again later", "R\u00e9essayez plus tard"));
            return qb;
        }
        int v = sec, unit = 0;   /* 0 giay, 1 phut, 2 gio */
        if (sec >= 3600) { v = (sec + 3599) / 3600; unit = 2; }
        else if (sec >= 60) { v = (sec + 59) / 60; unit = 1; }
        const char *u = unit == 2 ? T3("gi\u1edd", "hours", "heures") : unit == 1 ? T3("ph\u00fat", "minutes", "minutes")
                                                                              : T3("gi\u00e2y", "seconds", "secondes");
        snprintf(qb, sizeof(qb), "%s. %s %d %s", base, T3("Th\u1eed l\u1ea1i sau", "Try again in", "R\u00e9essayez dans"), v, u);
        return qb;
    }
    return code;
}

/* ---------- van ban (chi khi bat Hien chu): ghi chu tinh trang > STT / cau AI moi nhat; toi da 2 dong ---------- */
static void txt_refresh(void)
{
    if (!s_txt) return;   /* TAT: khong co nhan nao */
    const char *t = s_capb[0] ? s_capb : s_sub;
    lv_obj_set_hidden(s_txt, !t[0]);
    set_txt(s_txt, t);
}

/* Hang doi su kien fd_assist: STT = nguoi dung vua noi (bat dau luot moi), TTS = cau AI dang doc (thay the, kieu phu de),
 * EMO = cam xuc xiaozhi (llm.emotion) -> bieu thuc khi AI noi. Log serial "stt: ..." nam o fd_assist.c, khong phu thuoc man nay. */
static void events_pump(void)
{
    int kind;
    char buf[FD_AI_TEXT_MAX];
    bool changed = false;
    while (fd_assist_poll(&kind, buf, sizeof(buf))) {
        if (kind == FD_AI_EV_STT) {
            ESP_LOGI(TAG, "ev stt: %s", buf);
            s_act_ph = s_ph;
            strlcpy(s_sub, buf, sizeof(s_sub));
            s_emo = EMO_NONE;
            changed = true;
        } else if (kind == FD_AI_EV_TTS) {
            strlcpy(s_sub, buf, sizeof(s_sub));
            changed = true;
        } else if (kind == FD_AI_EV_EMO) {
            s_emo = emo_of(buf);
            ESP_LOGI(TAG, "ev emo: %s -> %d", buf, s_emo);
        } else if (kind == FD_AI_EV_ERR && buf[0]) {   /* loi nhe (vd het gio cho): hien ~4 s (neu bat Hien chu) */
            strlcpy(s_note, err_text(buf), sizeof(s_note));
            s_note_until = s_ph + NOTE_TICKS;
        }   /* INFO: bo qua */
    }
    if (changed) txt_refresh();
}

/* Nguoi dung cham / bam / noi: danh dau hoat dong; dang o che do nghi thi ket noi lai ngay. */
static void user_active(void)
{
    s_act_ph = s_ph;
    if (s_parked) {
        s_parked = false;
        s_retry_n = RETRY_TICKS;   /* khong cho 12 s sau loi cu */
    }
}

/* Phien fd_assist: tu mo khi vao man; mo lai khi phien truoc con dang dong (disconnect bat dong bo) va sau loi ~12 s. */
static void session_keep(fd_ai_state_t st)
{
    if (!s_parked) {   /* ~90 s khong hoat dong, hoac man hinh da tat: dong phien (tranh may chu doc loi tam biet roi ket noi lai vo han, giu man sang mai) */
        if (st == FD_AI_THINKING || st == FD_AI_SPEAKING) s_act_ph = s_ph;
        if (fd_display_is_asleep() || (s_ph - s_act_ph) >= PARK_TICKS) {
            s_parked = true;
            ESP_LOGI(TAG, "nghi: dong phien (%s)", fd_display_is_asleep() ? "tat man" : "khong hoat dong");
            fd_assist_disconnect();
        }
    }
    if (s_parked) { s_idle_n = 0; return; }
    if (fd_assist_active()) {
        s_retry_n = 0;
        lv_display_trigger_activity(NULL);   /* dang tro chuyen: khong tat man */
        if (!s_manual && st == FD_AI_IDLE) {   /* auto: nghe lien tuc */
            if (++s_idle_n >= LISTEN_IDLE_TICKS) { fd_assist_listen(true); s_idle_n = 0; }
        } else s_idle_n = 0;
        return;
    }
    s_idle_n = 0;
    if (st == FD_AI_ERROR && ++s_retry_n < RETRY_TICKS) return;
    s_retry_n = 0;
    s_sub[0] = 0;   /* phien moi: xoa chu cu */
    txt_refresh();
    fd_assist_connect();
}

static const char *st_name(int st)
{
    static const char *const n[] = {"off", "connecting", "idle", "listening", "thinking", "speaking", "error"};
    return (st >= 0 && st < (int)(sizeof(n) / sizeof(n[0]))) ? n[st] : "?";
}

/* ---------- cham vao mat (lop phu tam thoi) ---------- */
static bool in_face(const lv_point_t *p)
{
    return p->x >= s_hx1 && p->x <= s_hx2 && p->y >= s_hy1 && p->y <= s_hy2;
}

static void touch_gaze(const lv_point_t *p)   /* diem cham -> huong nhin (-1..1) */
{
    s_tg_x = clampf((float)(p->x - s_hcx) / ((float)s_ew * .9f), -1.f, 1.f);
    s_tg_y = clampf((float)(p->y - s_hcy) / ((float)s_eh * .9f), -1.f, 1.f);
}

static void on_tap(const lv_point_t *p)
{
    fd_ai_state_t st = fd_assist_state();
    if (st == FD_AI_ERROR) return;                                  /* loi: mat X giu nguyen */
    if (s_ph < s_cool_until) return;                                /* nghi sau chong mat / cau gat */
    if (s_rx >= 0 && s_rx_big && s_ph < s_rx_until) return;        /* dang chong mat / cau gat */
    if (s_ntap == MULTI_TAPS) { memmove(s_taps, s_taps + 1, (MULTI_TAPS - 1) * sizeof(s_taps[0])); s_ntap--; }
    s_taps[s_ntap++] = s_ph;
    int recent = 0;
    for (int i = 0; i < s_ntap; i++) if (s_ph - s_taps[i] <= (uint32_t)MS2T(2000)) recent++;
    s_flip = p->x < s_hcx;   /* nhay mat: mat gan cho cham */
    s_glance_until = 0;
    if (recent >= MULTI_TAPS) {   /* dap lien tuc: chong mat hoac cau gat ~1.5 s, roi nghi 2 s */
        s_rx = lv_rand(0, 1) ? EX_DIZZY : EX_ANNOY;
        s_rx_big = true;
        s_rx_from = s_wake_until = s_ph;
        s_rx_until = s_ph + MS2T(1500);
        s_cool_until = s_rx_until + MS2T(2000);
        s_ntap = 0;
        ESP_LOGI(TAG, "cham lien tuc -> %s", s_rx == EX_DIZZY ? "chong mat" : "cau gat");
        return;
    }
    static const uint8_t RK[3] = {EX_GIGGLE, EX_WINK, EX_LAUGH};
    int k;
    do { k = lv_rand(0, 2); } while (k == s_last_rk);   /* khong lap lai phan ung truoc */
    s_last_rk = k;
    s_rx = RK[k];
    s_rx_big = false;
    ex_t base = ex_pick(st);
    bool asleep = base == EX_DROWSY || base == EX_CLOSED;
    uint32_t glance = asleep ? 0 : MS2T(240);                      /* con nguoi nhin ve diem cham truoc */
    s_rx_from = s_ph + glance;
    s_glance_until = s_rx_from;
    s_wake_until = s_rx_from + (asleep ? MS2T(450) : 0);           /* ngu: mo mat ngac nhien + nhay mat truoc */
    s_rx_until = s_wake_until + lv_rand(MS2T(1000), MS2T(1500));
    if (asleep) {
        s_sleep_n = -MS2T(3000);   /* thuc day: mat tinh them ~3 s truoc khi buon ngu lai */
        s_blk_next = s_ph + MS2T(280);
    }
    ESP_LOGD(TAG, "cham: phan ung %d%s", s_rx, asleep ? " (danh thuc)" : "");
}

/* PRESSED / PRESSING / RELEASED / PRESS_LOST tren s_body. Khong chan, khong stop_processing: cu chi vuot van do ui_nav (indev) quyet. */
static void touch_cb(lv_event_t *e)
{
    if (s_gate || !s_mouth) return;
    lv_event_code_t c = lv_event_get_code(e);
    lv_indev_t *in = lv_event_get_indev(e);
    lv_point_t p = {0, 0};
    if (in) lv_indev_get_point(in, &p);
    if (c == LV_EVENT_PRESSED) {
        user_active();
        s_td = in && in_face(&p);
        s_tmoved = false;
        s_tx0 = p.x;
        s_ty0 = p.y;
        s_td_t0 = s_td_last = s_ph;
        if (s_td) touch_gaze(&p);
    } else if (c == LV_EVENT_PRESSING) {
        if (!s_td) return;
        s_td_last = s_ph;
        if (LV_ABS(p.x - s_tx0) >= TAP_SLOP_PX || LV_ABS(p.y - s_ty0) >= TAP_SLOP_PX) s_tmoved = true;
        touch_gaze(&p);   /* giu / keo: con nguoi theo ngon tay (muot nho lerp) */
    } else if (c == LV_EVENT_RELEASED) {
        bool tap = s_td && !s_tmoved && (s_ph - s_td_t0) < (uint32_t)TAP_MAX_TICKS &&
                   LV_ABS(p.x - s_tx0) < TAP_SLOP_PX && LV_ABS(p.y - s_ty0) < TAP_SLOP_PX;
        s_td = false;
        if (tap) on_tap(&p);
    } else if (c == LV_EVENT_PRESS_LOST) {   /* ui_nav gianh cu chi vuot (wait_release) */
        s_td = false;
    }
}

/* Phan ung dang hieu luc (-1 = khong): [glance] -> [thuc day: mat ngac nhien] -> phan ung. Loi / het gio -> bo. */
static int react_pick(fd_ai_state_t st)
{
    if (s_rx < 0) return -1;
    if (st == FD_AI_ERROR || s_ph >= s_rx_until) { s_rx = -1; return -1; }
    if (s_ph < s_rx_from) return -1;
    if (s_ph < s_wake_until) return EX_SURPRISE;
    return s_rx;
}

/* ---------- hoat hinh: noi tiep tham so ve bieu thuc dich, chi ve lai khi gia tri (luong tu) doi ---------- */
static void lerp_f(float *c, float t, float k)
{
    float d = t - *c;
    *c = fabsf(d) < .004f ? t : *c + d * k;
}

static void anim_step(fd_ai_state_t st)
{
    ex_t base = ex_pick(st);
    int rx = react_pick(st);
    ex_t ex = rx >= 0 ? (ex_t)rx : base;
    const expr_t *x = &EX[ex];                                                  /* mat */
    const expr_t *xm = (rx >= 0 && st != FD_AI_SPEAKING) ? x : &EX[base];      /* mieng: dang noi thi giu mieng cua phien (phan ung chi cham mat) */
    if ((int)ex != s_ex_prev) {
        ESP_LOGD(TAG, "expr %d -> %d", s_ex_prev, (int)ex);
        s_ex_prev = (int)ex;
    }
    if (s_td && (s_ph - s_td_last) > (uint32_t)MS2T(280)) s_td = false;   /* RELEASED bi chan (vuot) hoac mat su kien: huy, khong tinh tap */
    /* nhin: cham (theo ngon tay) > chong mat (xoay) > cau gat (nhin di) > quet (ket noi) / liec (nghi) > dao mat nhe moi 2-5 s */
    float gx = x->gx, gy = x->gy, kg = .35f;
    if (s_td || s_ph < s_glance_until) { gx = s_tg_x; gy = s_tg_y; kg = .5f; }
    else if (ex == EX_DIZZY) { gx = .8f * trig((int)s_ph * 20 + 90); gy = .8f * trig((int)s_ph * 20); kg = .6f; }
    else if (ex == EX_ANNOY) { gx = s_flip ? -.7f : .7f; gy = .15f; }
    else if (st == FD_AI_CONNECTING) gx = .7f * trig((int)s_ph * 9);
    else if (st == FD_AI_THINKING) gx = ((s_ph / 28) & 1) ? .6f : -.6f;
    else if (ex != EX_CLOSED) {
        if (s_ph >= s_gz_next) {
            s_gz_x = (float)lv_rand(0, 60) / 100.f - .3f;
            s_gz_y = (float)lv_rand(0, 40) / 100.f - .2f;
            s_gz_next = s_ph + lv_rand(MS2T(2000), MS2T(5200));
        }
        gx += s_gz_x;
        gy += s_gz_y;
    }
    lerp_f(&s_gx, gx, kg);
    lerp_f(&s_gy, gy, kg);
    /* muc mic -> con nguoi gian khi nghe */
    s_lv = st == FD_AI_LISTENING ? (s_lv * 2 + fd_assist_level()) / 3 : 0;
    float pr_add = (float)s_lv * .0012f;
    const float k = .28f;
    for (int i = 0; i < 2; i++) {
        bool rs = (rx >= 0 && s_flip) ? !i : i;   /* nhay mat: mat ben cho cham (flip) */
        float to = x->open + (rs ? x->r_open : 0.f), tc = x->cut + (rs ? x->r_cut : 0.f), tl = x->lift + (rs ? x->r_lift : 0.f);
        if (ex == EX_DIZZY) to *= .88f + .12f * trig((int)s_ph * 20 + 45);   /* mat nhip nhap khi chong mat */
        lerp_f(&s_cur[i].open, to, k);
        lerp_f(&s_cur[i].tilt, x->tilt, k);
        lerp_f(&s_cur[i].cut, tc, k);
        lerp_f(&s_cur[i].slope, x->slope, k);
        lerp_f(&s_cur[i].lift, tl, k);
        lerp_f(&s_cur[i].pr, x->pr + (x->pr > 0.f ? pr_add : 0.f), k);
    }
    /* nhay mat: ~ moi 2.5-5.5 s (doi khi nhay doi); khong nhay khi nham / X / mat cuoi */
    static const uint8_t BLK[] = {62, 26, 8, 8, 30, 72};
    bool can = !x->xeyes && x->lift < .3f && x->open > .3f;
    if (s_blk_i < 0 && can && s_ph >= s_blk_next) s_blk_i = 0;
    int pct = 100;
    if (s_blk_i >= 0) {
        pct = BLK[s_blk_i];
        if (++s_blk_i >= (int)sizeof(BLK)) {
            s_blk_i = -1;
            s_blk_next = s_ph + (lv_rand(0, 99) < 18 ? 9 : lv_rand(MS2T(2500), MS2T(5500)));
        }
    }
    s_xmode = x->xeyes;
    eq_t q;
    memset(&q, 0, sizeof(q));
    for (int i = 0; i < 2; i++) {
        s_eff[i] = s_cur[i];
        s_eff[i].open = s_cur[i].open * (float)pct / 100.f;
        const float f[6] = {s_eff[i].open, s_eff[i].tilt, s_eff[i].cut, s_eff[i].slope, s_eff[i].lift, s_eff[i].pr};
        for (int j = 0; j < 6; j++) q.v[i][j] = (int16_t)lroundf(f[j] * 200.f);
    }
    q.gx = (int16_t)lroundf(s_gx * 100.f);
    q.gy = (int16_t)lroundf(s_gy * 100.f);
    q.x = s_xmode;
    if (memcmp(&q, &s_eq, sizeof(q)) != 0) {   /* mat / con nguoi doi that su moi ve lai */
        s_eq = q;
        pupils_layout();
        for (int i = 0; i < 2; i++) lv_obj_invalidate(s_eye[i]);
    }
    /* mieng: noi = mo dong ngau nhien moi ~80 ms (khop khau hinh, khong co muc loa) */
    float mh_t = xm->mh, sm_t = xm->smile;
    float km = .30f;
    if (st == FD_AI_SPEAKING) {
        if (!(s_ph & 1)) s_mh_rnd = (float)lv_rand(0, 100) / 100.f;
        mh_t = clampf(xm->mh * (.2f + 1.f * s_mh_rnd), 0.f, 1.f);
        km = .55f;
    } else if (xm == x && rx >= 0) {   /* mieng cua phan ung */
        if (xm->mk == MK_OPEN) { mh_t = xm->mh * (.45f + .55f * (trig((int)s_ph * 40) * .5f + .5f)); km = .5f; }   /* khuc khich */
        if (ex == EX_DIZZY) sm_t = .45f * trig((int)s_ph * 25);   /* mieng luon */
    }
    lerp_f(&s_mw, xm->mw, k);
    lerp_f(&s_smile, sm_t, k);
    lerp_f(&s_mh, mh_t, km);
    s_mk = xm->mk;
    mq_t m;
    memset(&m, 0, sizeof(m));
    m.mw = (int16_t)lroundf(s_mw * 200.f);
    m.smile = (int16_t)lroundf(s_smile * 100.f);
    m.mh = (int16_t)lroundf(s_mh * (float)(s_mhgt - 12));   /* theo px: chi ve khi cao doi >= 1 px */
    m.mk = s_mk;
    if (memcmp(&m, &s_mq, sizeof(m)) != 0) {
        s_mq = m;
        lv_obj_invalidate(s_mouth);
    }
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_mouth) return;
    s_ph++;
    events_pump();
    session_keep(fd_assist_state());
    fd_ai_state_t st = fd_assist_state();   /* doc lai: connect vua doi sang CONNECTING */
    if ((int)st != s_last_st) {   /* chi log khi doi (tick 40 ms: chuyen qua nhanh co the bi gop) */
        char ec[24] = "";
        if (st == FD_AI_ERROR) fd_assist_config("err", ec, sizeof(ec));
        ESP_LOGI(TAG, "state %s -> %s t=%lld%s%s", s_last_st < 0 ? "-" : st_name(s_last_st), st_name(st),
                 (long long)(esp_timer_get_time() / 1000), ec[0] ? " err=" : "", ec);
        s_last_st = (int)st;
    }
    if (st == FD_AI_IDLE || st == FD_AI_OFF) s_sleep_n++;
    else s_sleep_n = 0;
    if (st != FD_AI_SPEAKING && st != FD_AI_THINKING) s_emo = EMO_NONE;   /* cam xuc chi giu qua nghi -> noi */
    if (s_txt) {   /* ghi chu "Dang ket noi" / loi: chi khi bat Hien chu */
        char code[24] = "";
        const char *cap = "";
        if (st == FD_AI_CONNECTING) cap = TT("\u0110ang k\u1ebft n\u1ed1i", "Connecting");
        else if (st == FD_AI_ERROR) {
            fd_assist_config("err", code, sizeof(code));
            cap = code[0] ? err_text(code) : TT("C\u00f3 l\u1ed7i", "Oops");
        } else if (s_note_until > s_ph) cap = s_note;
        if (strcmp(s_capb, cap) != 0) {
            strlcpy(s_capb, cap, sizeof(s_capb));
            txt_refresh();
        }
    }
    anim_step(st);
}

static lv_obj_t *plain(lv_obj_t *p, int w, int h)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, w, h);
    lv_obj_set_clickable(o, false);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *dot(lv_obj_t *p, uint32_t c)
{
    lv_obj_t *o = plain(p, 8, 8);
    lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(c), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

/* Bo cuc: mat to, can giua; mieng ngay duoi. Khi bat chu: khoi mat+mieng can giua vung phia tren dong chu (2 dong) o day man. */
static void face_create(lv_obj_t *parent)
{
    int W = lv_display_get_horizontal_resolution(NULL), H = lv_display_get_vertical_resolution(NULL);
    int gap = W >= 300 ? 20 : 14;
    s_ew = LV_MIN(120, (W - 28 - gap) / 2);
    s_ew = LV_MIN(s_ew, EW_MAX);
    s_eh = s_ew * (W < H ? 92 : 78) / 100;   /* doc: mat cao hon cho dep (man dai) */
    s_mg = s_eh * 36 / 100;
    s_mwid = s_ew + 8;
    s_mhgt = s_ew * 40 / 100;
    s_lw = s_ew >= 110 ? 7 : 6;
    for (int x = 0; x < s_ew; x++) {   /* ho so hat de: 1 - |t|^2.1 (nhon hai dau, day o giua) */
        float t = fabsf(((float)x + .5f) / (float)s_ew * 2.f - 1.f);
        s_prof[x] = 1.f - powf(t, 2.1f);
    }
    int lh = lv_font_get_line_height(&fd_font_noto_14);
    int txt_y = H - 8 - 2 * lh;
    int block = s_eh + s_eh / 5 + s_mhgt;
    int area = s_show_text ? txt_y - 4 : H;
    int top = (area - block) / 2;
    if (top < 4) top = 4;
    int x0 = (W - (2 * s_ew + gap)) / 2;
    for (int i = 0; i < 2; i++) {
        s_eye[i] = plain(parent, s_ew, s_eh + 2 * s_mg);
        lv_obj_set_pos(s_eye[i], x0 + i * (s_ew + gap), top - s_mg);
        lv_obj_add_event_cb(s_eye[i], eye_draw_cb, LV_EVENT_DRAW_MAIN, (void *)(intptr_t)i);
        s_pup[i] = dot(s_eye[i], 0x000000);
        s_hl[i] = dot(s_pup[i], 0xFFFFFF);
    }
    s_mouth = plain(parent, s_mwid, s_mhgt);
    lv_obj_set_pos(s_mouth, (W - s_mwid) / 2, top + s_eh + s_eh / 5);
    s_hx1 = x0 - 12;   /* vung cham = mat + mieng (them le 12 px) */
    s_hx2 = x0 + 2 * s_ew + gap + 12;
    s_hy1 = top - 14;
    s_hy2 = top + s_eh + s_eh / 5 + s_mhgt + 10;
    s_hcx = W / 2;
    s_hcy = top + s_eh / 2;
    lv_obj_add_event_cb(s_mouth, mouth_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    if (s_show_text) {   /* TAT (mac dinh): khong tao nhan nao */
        s_txt = ui_label_create(parent, "", &fd_font_noto_14, TXT_MUTED);
        lv_obj_set_size(s_txt, W - 24, 2 * lh);
        lv_obj_set_pos(s_txt, 12, txt_y);
        lv_label_set_long_mode(s_txt, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(s_txt, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_hidden(s_txt, true);
    }
}

static void build(lv_obj_t *scr)
{
    s_body = ui_page_create(scr);
    s_gate = !fd_ota_is_paired();   /* fd_assist can thiet bi da ghep (token) */
    s_sub[0] = s_note[0] = s_capb[0] = 0;
    s_note_until = 0;
    s_idle_n = 0;
    s_last_st = -1;
    s_retry_n = RETRY_TICKS;   /* vao man: ket noi ngay, khong cho 12 s du phien truoc loi */
    s_parked = false;
    s_act_ph = 0;              /* s_ph dat ve 0 o build */
    if (s_gate) { ui_pair_gate(s_body); return; }
    char m[8];
    fd_assist_setup_get_mode(m, sizeof(m));
    s_manual = !strcmp(m, "manual");
    fd_assist_set_mode(m);   /* che do da chon o man thiet lap thang may chu: auto | manual */
    s_show_text = fd_assist_setup_get_show_text();

    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);   /* nen DEN nhu anh mau */
    lv_obj_set_scrollable(s_body, false);
    lv_obj_set_layout(s_body, LV_LAYOUT_NONE);   /* dat vi tri tuyet doi (bo flex cua ui_page_create) */
    lv_obj_set_style_pad_all(s_body, 0, 0);
    face_create(s_body);
    lv_obj_set_clickable(s_body, true);   /* nhan cham (con deu khong clickable -> su kien den s_body); khong bat gesture / scroll */
    lv_obj_add_event_cb(s_body, touch_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_body, touch_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_body, touch_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_body, touch_cb, LV_EVENT_PRESS_LOST, NULL);
    s_td = s_tmoved = s_flip = s_rx_big = false;
    s_rx = s_last_rk = -1;
    s_ntap = 0;
    s_rx_from = s_wake_until = s_rx_until = s_glance_until = s_cool_until = 0;
    s_tg_x = s_tg_y = 0.f;

    s_emo = EMO_NONE;
    s_ex_prev = -1;
    s_sleep_n = 0;
    s_ph = 0;
    s_lv = 0;
    s_xmode = false;
    s_blk_i = -1;
    s_blk_next = MS2T(1800);
    s_gz_next = 0;
    s_gz_x = s_gz_y = 0.f;
    s_gx = s_gy = 0.f;
    s_mh_rnd = 0.f;
    memset(&s_eq, 0x7F, sizeof(s_eq));   /* khac moi gia tri: ep ve lan dau */
    memset(&s_mq, 0x7F, sizeof(s_mq));
    const expr_t *x0 = &EX[EX_NEUTRAL];   /* khoi dau o bieu thuc binh thuong (khong nhay tu hinh rong) */
    for (int i = 0; i < 2; i++) {
        s_cur[i] = (eyep_t){x0->open, x0->tilt, x0->cut, x0->slope, x0->lift, x0->pr};
        s_eff[i] = s_cur[i];
    }
    s_mw = x0->mw;
    s_smile = x0->smile;
    s_mh = 0.f;
    s_mk = x0->mk;
    s_tmr = lv_timer_create(tick_cb, TICK_MS, NULL);
    tick_cb(NULL);
    ESP_LOGI(TAG, "vao man (%s, chu %s)", s_manual ? "nhan giu" : "lien tuc", s_show_text ? "bat" : "tat");
}

static void destroy(void)
{
    face_forget();   /* timer + con tro: objects se bi xoa cung screen */
    ESP_LOGI(TAG, "roi man t=%lld (state %s)", (long long)(esp_timer_get_time() / 1000), st_name(fd_assist_state()));
    fd_assist_disconnect();   /* dong phien (bat dong bo, khong chan) */
    s_body = NULL;
}

/* Nut CUNG (khong phai nut tren man hinh): manual = bam bat dau noi / bam lai gui; moi che do: dang tra loi -> ngat. */
static bool on_button(const fd_evt_button_t *b)
{
    if (s_gate || !s_mouth) return false;
    if (b->action != FD_BTN_CLICK) return false;   /* giu Nut 1 = quay lai, giu Nut 2 = bang nhanh (ui_nav) */
    if (ui_btn_user_pos(b->index) < 0) return true;
    user_active();
    fd_ai_state_t st = fd_assist_state();
    if (st == FD_AI_SPEAKING || st == FD_AI_THINKING) fd_assist_abort();
    else if (s_manual && st == FD_AI_LISTENING) fd_assist_listen(false);
    else if (s_manual && st == FD_AI_IDLE) fd_assist_listen(true);
    return true;
}

/* Vuot sang trai o giua man (khong bat dau o mep trai/phai) -> thiet lap Tro ly; Bat dau o man do se vao lai. */
static void on_swipe(int dir)
{
    if (dir < 0 && !s_gate) fd_ui_show(FD_SCR_ASSIST_SETUP);
}

const ui_screen_t g_scr_assistant = {
    .name = "assistant", .parent = FD_SCR_HOME, .build = build, .destroy = destroy,
    .on_button = on_button, .on_swipe = on_swipe,
};
