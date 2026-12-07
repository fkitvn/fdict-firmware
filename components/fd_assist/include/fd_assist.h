#pragma once
/* 5.7.0 Tro ly AI: mot phien hoi dap giong noi voi xiaozhi-esp32-server (giao thuc WebSocket v1).
 * Ket noi (URL, token, device_id, client_id) lay tu may chu FDict: POST /api/study/ai/config (token thiet bi). Ten, ngon ngu,
 * che do, vai tro la thiet lap tren may (NVS fd/ai_*, scr_assistant_setup.c), gui kem trong WebSocket hello: {"assistant":{...}}.
 * Nguoi dung khong ghep ma 6 so cua xiaozhi: may chu FDict tu cap token + danh tinh thiet bi.
 * Moi ham deu an toan goi tu bat ky task nao (ke ca may ao Berry stack PSRAM): chi dat co / day hang doi / doc bien,
 * KHONG cham flash, NVS, LVGL (chi task fd_ai_ctl doc NVS fd/ai_* mot lan luc ket noi). Mang, am thanh, Opus chay trong task rieng cua fd_assist. */
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    FD_AI_OFF = 0,      /* chua ket noi / da dong */
    FD_AI_CONNECTING,   /* lay cau hinh + mo WebSocket + hello */
    FD_AI_IDLE,         /* san sang, cho nguoi dung noi */
    FD_AI_LISTENING,    /* mic dang gui len may chu */
    FD_AI_THINKING,     /* da gui xong, cho tra loi */
    FD_AI_SPEAKING,     /* dang phat tra loi */
    FD_AI_ERROR,        /* loi; ma loi: fd_assist_config("err") */
} fd_ai_state_t;

typedef enum {
    FD_AI_EV_STT = 1,   /* chu nguoi dung vua noi (may chu nhan dang) */
    FD_AI_EV_TTS,       /* cau tra loi dang doc */
    FD_AI_EV_EMO,       /* cam xuc (happy, sad, ...) */
    FD_AI_EV_ERR,       /* ma loi ngan */
    FD_AI_EV_INFO,      /* thong bao khac cua may chu */
} fd_ai_ev_t;

#define FD_AI_TEXT_MAX 480

/* Che do hoi thoai cuc bo ("auto" | "manual"; NULL/rong = theo may chu). Goi truoc fd_assist_connect; ghi de mode may chu tra ve. */
void fd_assist_set_mode(const char *mode);
bool fd_assist_connect(void);           /* bat dau phien (bat dong bo); false = dang co phien */
void fd_assist_disconnect(void);        /* dong phien (bat dong bo, khong chan) */
bool fd_assist_listen(bool on);         /* true: bat mic (cat loi dang noi); false: gui xong, cho tra loi */
void fd_assist_abort(void);             /* cat cau tra loi dang phat */
bool fd_assist_text(const char *text);  /* hoi bang chu (khong qua mic) */
fd_ai_state_t fd_assist_state(void);
int fd_assist_level(void);              /* muc mic 0..100 */
bool fd_assist_active(void);            /* phien dang mo (giu man hinh sang) */
/* Lay mot su kien (FIFO). text: UTF-8 da loc ky tu font Noto khong ve duoc. */
bool fd_assist_poll(int *kind, char *text, size_t cap);
/* "name" "lang" (vi|en|fr) "mode" (manual|auto) "role" (tutor|friend|quiz) "err" "show_text" "setup_done" -> chuoi; false = khong co. */
bool fd_assist_config(const char *key, char *out, size_t cap);
/* 5.7.2: cache thiet lap. load/flush chi goi tu LVGL (hoac ctl). set chi sua RAM + co dirty, an toan tu VM. Ten luon FDict Ai. */
void fd_assist_prefs_load(void);
void fd_assist_prefs_flush(void);
bool fd_assist_config_set(const char *key, const char *val);

#ifdef __cplusplus
}
#endif
