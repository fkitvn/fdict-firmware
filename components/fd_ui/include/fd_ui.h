#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FD_SCR_HOME = 0,
    FD_SCR_SETTINGS,
    FD_SCR_WIFI,
    FD_SCR_ABOUT,       /* Cai dat > Thong tin phien ban */
    FD_SCR_ROTATION,    /* Cai dat > Huong xoay man hinh */
    FD_SCR_BRIGHTNESS,  /* Cai dat > Do sang man hinh */
    FD_SCR_FLASHCARD,   /* Flash cards from synced decks */
    FD_SCR_PRACTICE,    /* Luyen tap (Practice, truoc la Quiz) */
    FD_SCR_SYNC,        /* Offline/cloud study and statistics */
    FD_SCR_STATS,       /* Offline/cloud study and statistics */
    FD_SCR_VOLUME,      /* Cai dat > Am luong */
    FD_SCR_TIMEOUT,     /* Cai dat > Thoi gian cho man hinh */
    FD_SCR_DEEP_SLEEP,  /* Cai dat > Ngu sau sau */
    FD_SCR_PIN,         /* Cai dat > Ma PIN; xac nhan tat may */
    FD_SCR_POS,         /* 2.3.5 Phan loai tu */
    FD_SCR_CLOZE,       /* 2.3.5 Dien tu */
    FD_SCR_DICT,        /* 2.3.5 Tu dien online */
    FD_SCR_PAIR,        /* Cai dat > Ghep thiet bi */
    FD_SCR_LANG,        /* Cai dat > Ngon ngu / Language (1.3.0) */
    FD_SCR_SENTENCE,    /* 2.1.6 Sap xep thanh cau */
    FD_SCR_MICTEST,     /* 2.1.8 Thu micro; 2.2.3 Che do nha phat trien > Thu loa & micro */
    FD_SCR_DEVMODE,     /* 2.2.2 Cai dat > Che do nha phat trien (cong tac + cong cu kiem tra) */
    FD_SCR_BTNTEST,     /* 2.2.2 ... > Thu 4 nut bam */
    FD_SCR_WARRANTY,    /* Cai dat > Thong tin bao hanh */
    FD_SCR_PHONE_QR,    /* Bang nhanh > Dien thoai: QR mo trang web tren dien thoai */
    FD_SCR_DECK,        /* 4.3.3 man chon bo tu dung chung 5 module hoc */
    FD_SCR_LISTEN,      /* Nghe cau AI, nhap chu cai dau */
    FD_SCR_SPELL,       /* 4.5.3 Chinh ta: ghep tu tu ky tu da xao */
    FD_SCR_GAMES,       /* 4.8.0 Tro choi (Hung tu + goi tai tu may chu) */
    FD_SCR_SHADOW,      /* Nhai: doan van online, chu cuon, khong cham diem */
    FD_SCR_ASSIST,      /* 5.7.0 Tro ly AI (goi Berry loai assistant + fd_assist) */
    FD_SCR_ASSIST_SETUP,/* 5.7.0 Tro ly AI > thiet lap (ten, ngon ngu, che do, vai tro); ui_nav dua moi lan vao FD_SCR_ASSIST qua man nay */
    FD_SCR_COUNT,
} fd_scr_t;

/* Goi truoc fd_display_init neu vua thuc tu ngu sau: dung ULP dem cham va tra chan cam ung ve GPIO. */
void fd_sleep_after_wake(void);
/* Dang ky xu ly su kien (nut, WiFi, gio) va hien man dau tien. Goi sau fd_display_init(). */
esp_err_t fd_ui_start(fd_scr_t first);
/* Chuyen man (an toan tu bat ky task/callback nao). */
void fd_ui_show(fd_scr_t scr);
/* Mo man choi cua mot feature berry da cai. */
void fd_ui_open_berry(const char *id);
/* Che do nha phat trien (Cai dat), luu NVS fd/devmode, mac dinh tat. */
bool fd_ui_devmode_get(void);
/* Thong bao ngan (vien bo tron gan day man, tu an ~1.2s, goi lai thi khoi dong lai, khong chong).
 * Goi trong task LVGL (dang giu lock). */
void fd_ui_toast(const char *text);
/* Thiet lap Tro ly AI (NVS fd/ai_*; scr_assistant_setup.c, man cau hinh duy nhat). Doc tu cache RAM nen goi duoc tu task khac
 * sau khi man Tro ly da mo. Lan goi dau (chua doc NVS) phai o task LVGL. Ten: mac dinh FDict Ai;
 * lang: vi | en | fr (vi); mode: auto | manual (auto); role: tutor | friend | quiz (tutor). */
bool fd_assist_setup_done(void);
void fd_assist_setup_get_name(char *out, size_t cap);
void fd_assist_setup_get_lang(char *out, size_t cap);
void fd_assist_setup_get_mode(char *out, size_t cap);
void fd_assist_setup_get_role(char *out, size_t cap);
bool fd_assist_setup_get_show_text(void);   /* NVS fd/ai_show_text: hien STT + cau tra loi duoi mat (mac dinh false) */

#ifdef __cplusplus
}
#endif
