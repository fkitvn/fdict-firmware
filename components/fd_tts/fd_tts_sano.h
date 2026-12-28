#pragma once
/* 5.8.4 (dev): giong tieng Anh sanoTTS en-hfc-26k (24 kHz, runtime snt_tiny MIT) + G2P espeak-ng (en-us).
 * Chay trong task rieng "fd_sano" (stack 64 KB o PSRAM: espeak can ~48 KB stack, fd_audio chi co 12 KB).
 * Du lieu espeak-ng va model nhung trong app (OTA mang theo), doc qua VFS chi doc "/espeak" (khong ghi flash).
 * Dau ra: PCM int16 mono 16 kHz (doi 24k -> 16k bang loc windowed-sinc 3:2) trong PSRAM.
 * Moi luc chi 1 viec; API goi tu 1 task (fd_audio, qua fd_tts.c). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FD_TTS_SANO_TEXT_MAX 512   /* byte UTF-8 toi da moi viec (dai hon bi cat o ranh gioi ky tu) */

/* Tao task + khoi tao nen (VFS, espeak-ng, model, arena). Goi nhieu lan duoc. */
void fd_tts_sano_start(void);
/* true khi da khoi tao xong va dung duoc. */
bool fd_tts_sano_ready(void);
/* Giao 1 viec (text UTF-8, toc do 50..200 %). ESP_ERR_INVALID_STATE neu chua san sang / dang ban. */
esp_err_t fd_tts_sano_submit(const char *text, int speed_pct);
/* Viec da xong chua? Cho toi da wait_ms (0 = khong cho). true ca khi khong co viec nao. */
bool fd_tts_sano_poll(uint32_t wait_ms);
/* Lay ket qua viec da xong: *out (heap PSRAM, nguoi goi free()), *count mau. Loi -> *out NULL. */
esp_err_t fd_tts_sano_take(int16_t **out, size_t *count);
/* Van ban (da lam sach, cat <= FD_TTS_SANO_TEXT_MAX) cua viec gan nhat - de Pico doc lai khi sanoTTS loi. */
const char *fd_tts_sano_last_text(void);
/* Huy viec dang chay (cho task dung han, thuong < 50 ms; phan G2P khong ngat duoc), bo ket qua. */
void fd_tts_sano_cancel(void);

#ifdef __cplusplus
}
#endif
