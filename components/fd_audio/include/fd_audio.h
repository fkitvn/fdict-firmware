#pragma once
/* Am thanh: ES8311 (I2C chung 0x18) + I2S std 16 kHz, loa qua PA GPIO1 (active-low).
 * Khoi tao luoi o lan phat dau; phat trong task rieng (khong chan task LVGL); PA chi bat khi dang phat. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Am phan hoi tra loi: true = ting (~200 ms), false = buzz tram 2 not (~280 ms). Xep hang doi nhu phat am (khong chan). */
esp_err_t fd_audio_feedback(bool correct);
/* Chuong 2 not ngan (~300 ms), dung khi khong co am tu. */
esp_err_t fd_audio_beep(void);
/* Bao thuc het gio: 6 tieng cao xen ke, khoang 1 giay. */
esp_err_t fd_audio_alarm(void);
/* Phat PCM 16-bit mono 16 kHz (chuan hoa ve muc chung khi phat, khong sua bo dem). Bo dem phai ton tai den khi phat xong. */
esp_err_t fd_audio_play_pcm(const int16_t *samples, size_t count);
/* Doc tu tieng Anh bang TTS tren may (Pico) trong task am thanh; loi tong hop -> chuong. text < 40 ky tu. */
esp_err_t fd_audio_say(const char *text);
/* Doc mot doan dai (Nhại). Pico cat thanh manh ngan trong task am thanh. Chuoi duoc sao chep, toi da 2400 byte. */
esp_err_t fd_audio_say_long(const char *text);
esp_err_t fd_audio_say_long_speed(const char *text, int speed_pct);
/* Cat ngay doan dai: tat PA, bo manh con lai, khong de duoi tieng. */
void fd_audio_say_stop(void);
/* Phat file PCM cache (16-bit mono 16 kHz, doc theo khoi trong task am thanh) neu co; khong co -> Pico doc text roi goi
 * miss_cb(text) (tu task am thanh, phai khong chan). path < 48, text < 40 ky tu. */
esp_err_t fd_audio_say_cached(const char *path, const char *text);
/* Nhu say_cached + tuy chon: FD_SAY_NO_FILE bo qua bo tu/cache (chi Pico), FD_SAY_NO_PICO khong co file -> chuong,
 * FD_SAY_NO_DL khong bao miss (khong tai nen). reps 1..2 lan doc. path co the rong khi co flags. */
#define FD_SAY_NO_FILE 1u
#define FD_SAY_NO_PICO 2u
#define FD_SAY_NO_DL   4u
esp_err_t fd_audio_say_ex(const char *path, const char *text, unsigned flags, int reps);
void fd_audio_set_miss_cb(void (*cb)(const char *text));
/* Tra am trong bo tu offline truoc cache (goi tu task am thanh): true -> phat path[off, off+len). */
void fd_audio_set_lookup_cb(bool (*cb)(const char *word, char *path, size_t plen, uint32_t *off, uint32_t *len));

/* 4.6.10: MUC AM CHUNG cho moi am ra loa (giong doc Pico, am tu, chuong, phan hoi dung/sai, bip am luong, thu loa,
 * nghe lai ghi am). Goc: giong doc Pico (RMS doan co tieng ~ -17 dBFS, 4.6.10); 4.7.0 -14 dBFS; 4.7.1 -12 dBFS (bo
 * gioi han mem cham ~2-4% mau, dinh TTS giam 0.5-4.6 dB). fd_audio tu chuan hoa moi nguon ve
 * FD_AUDIO_TARGET_RMS_DBFS, qua bo gioi han mem tran FD_AUDIO_PEAK_CEIL_DBFS (khong cat cung). Am luong nguoi dung va
 * tran codec 0 dB ap dung SAU. Muon ca may to/nho hon: doi 1 hang so nay (moi +1 dB = +1 dB moi nguon). */
#define FD_AUDIO_TARGET_RMS_DBFS (-12.0f)
#define FD_AUDIO_PEAK_CEIL_DBFS  (-1.0f)

/* Am luong 0..100 (0 = tat tieng: khong phat, PA tat). Luu NVS fd/vol, mac dinh 100 (4.1.3). */
void fd_audio_set_volume(int vol);
int fd_audio_get_volume(void);
/* true khi dang phat (vd: khong cho man hinh ngu). */
bool fd_audio_is_playing(void);
/* true khi dang phat HOAC con yeu cau trong hang doi (vd: tong hop TTS chua xong). */
bool fd_audio_busy(void);
/* Truoc khi tat nguon: tat PA, mute codec, chan phat tiep. */
void fd_audio_power_off(void);
/* Reset codec ES8311 + PA (PA tat ~50 ms, khoi dong lai I2S, reset mem codec, init lai). Lan dau (boot): khoi tao
 * phan cung ngay (reset "boot"); sau do (thuc man hinh): xep yeu cau reset "wake" cho task am thanh (khong chan). */
void fd_audio_reset_codec(void);
/* 2.1.8 Ghi am thu (mic ES8311): ghi toi max_ms (200..30000, tu dung) vao path (< 48 ky tu; WAV 16 kHz mono 16-bit,
 * ghi de file cu) trong task am thanh. Ghi vao PSRAM, luu file khi xong. stop: dung som (van luu phan da ghi).
 * active: dang ghi/luu; ms: thoi luong da ghi; level: 0..100 (dB -60..0); result: ket qua lan ghi cuoi. */
esp_err_t fd_audio_rec_start(const char *path, uint32_t max_ms);
void fd_audio_rec_stop(void);
bool fd_audio_rec_active(void);
uint32_t fd_audio_rec_ms(void);
int fd_audio_rec_level(void);
esp_err_t fd_audio_rec_result(void);
/* Phat file WAV do fd_audio_rec_start ghi (xep hang nhu phat am, chuan hoa ve muc chung, theo am luong he thong). */
esp_err_t fd_audio_play_wav(const char *path);

/* 5.7.0 Luong hai chieu cho Tro ly AI: 16 kHz mono 16-bit, mot phien doc quyen trong task am thanh
 * (Pico, chuong xep hang cho toi khi dong). Ban song cong: mic bat thi PA tat va bo phan dang phat.
 * open/close goi tu task thuong (khong phai LVGL vi close cho toi 1 s). read/write tu task ma hoa rieng.
 * Vong dem nam o PSRAM, cap mot lan va giu lai. write tra so mau da nhan (0 khi mic dang bat hoac chua mo). */
esp_err_t fd_audio_duplex_open(void);
void fd_audio_duplex_close(void);
bool fd_audio_duplex_is_open(void);
void fd_audio_duplex_mic(bool on);
void fd_audio_duplex_flush(void);
bool fd_audio_duplex_playing(void);
int fd_audio_duplex_level(void);
size_t fd_audio_duplex_read(int16_t *pcm, size_t max, uint32_t timeout_ms);
/* Debug: byte dang cho trong vong mic / vong phat (khong khoa). */
void fd_audio_duplex_fill(size_t *mic_bytes, size_t *play_bytes);
size_t fd_audio_duplex_write(const int16_t *pcm, size_t n, uint32_t timeout_ms);

/* 5.7.8 Clip PSRAM (Word Hunt): phat PCM 16 kHz mono 16-bit tu bo dem nguoi goi trong mot phien cua task am thanh.
 * loop: noi vong lien mach, PA khong tat giua cac vong. Tam dung ghi im lang (PA tat sau 3 s). Chuan hoa ve muc chung,
 * theo am luong he thong (0 = khong ra loa nhung dong ho vi tri van chay). Khong chay khi phien Tro ly AI dang mo.
 * Bo dem phai ton tai toi khi fd_audio_clip_stop() tra ve (cho toi da 1 s, goi tu task thuong, khong phai LVGL). */
esp_err_t fd_audio_clip_start(const int16_t *pcm, size_t count, bool loop);
void fd_audio_clip_stop(void);
void fd_audio_clip_pause(bool on);
void fd_audio_clip_loop(bool on);
bool fd_audio_clip_active(void);   /* dang xep hang / dang phat */
bool fd_audio_clip_done(void);     /* phat het clip (khong lap) */
uint32_t fd_audio_clip_loops(void);
/* Mau dang ra loa trong clip (0..count, da tru do tre DMA): dong ho cho hinh dong bo theo tieng. */
uint32_t fd_audio_clip_pos_samples(void);
/* 5.8.7 Video yeu thich: phien clip NOI TIEP (khong lap, AGC lien tuc). Moi doan PCM thuoc nguoi goi.
 * fd_audio_clip_queue xep 1 doan ke tiep (false neu da co doan cho / khong co phien noi tiep); clip_run noi ngay khi het doan
 * dang phat, khong khoang lang. Het doan ma chua co doan ke: ghi im lang giu phien (fd_audio_clip_hold(false) -> ket thuc
 * binh thuong, fd_audio_clip_done). Doan cu khong con duoc doc sau khi fd_audio_clip_segs() tang; moi doan tha sau
 * fd_audio_clip_stop(). fd_audio_clip_played: tong mau da ra loa tu dau phien (cong don qua cac doan, tru do tre DMA). */
esp_err_t fd_audio_clip_stream_start(const int16_t *pcm, size_t count);
bool fd_audio_clip_queue(const int16_t *pcm, size_t count);
bool fd_audio_clip_queued(void);
void fd_audio_clip_hold(bool on);
uint32_t fd_audio_clip_segs(void);
uint32_t fd_audio_clip_played(void);


#ifdef __cplusplus
}
#endif
