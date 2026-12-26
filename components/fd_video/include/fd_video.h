#pragma once
/* 5.7.8 Video ngu canh (Word Hunt): clip cau thoai YouTube ngan tu may chu (web-app /api/devices/word-hunt/...).
 * May chu cat clip ngay khi may yeu cau, khong luu: .fdv (FDV1) = JPEG 320x180 + PCM 16 kHz mono.
 * Moi viec mang / giai ma chay trong task "fd_video" (tu tao khi co lenh, tu thoat khi ranh): ham API chi dat co /
 * xep lenh, an toan goi tu task may ao Berry hoac LVGL. Bo dem .fdv (<= 2 MB PSRAM) chi ton tai khi dang phat:
 * lenh moi / fd_video_stop huy viec dang lam va giai phong ngay. Hinh khoa theo vi tri tieng (fd_audio_clip_pos_samples). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FD_VIDEO_W         320
#define FD_VIDEO_H         180
#define FD_VIDEO_CLIPS     5
#define FD_VIDEO_TEXT_LEN  192
#define FD_VIDEO_TITLE_LEN 96

typedef enum {
    FD_VIDEO_IDLE = 0,
    FD_VIDEO_SEARCHING,   /* dang tim cau thoai chua tu */
    FD_VIDEO_READY,       /* co danh sach clip (fd_video_clip_count) */
    FD_VIDEO_LOADING,     /* may chu dang cat + tai clip */
    FD_VIDEO_PLAYING,
    FD_VIDEO_PAUSED,
    FD_VIDEO_ENDED,       /* het clip (khong lap): fd_video_resume phat lai tu dau */
    FD_VIDEO_ERROR,       /* fd_video_err: no_clips net auth busy server too_large bad_clip mem http_NNN */
} fd_video_state_t;

/* Tim toi da FD_VIDEO_CLIPS clip chua tu (huy viec dang lam). */
void fd_video_search(const char *word);
/* Tai + phat clip idx cua lan tim gan nhat (huy clip dang phat, giai phong bo dem cu). */
void fd_video_play(int idx);
void fd_video_pause(void);
void fd_video_resume(void);
void fd_video_set_loop(bool on);
/* Dung moi viec, giai phong bo dem .fdv ngay khi task thoat vong (khong chan). Giu danh sach clip. */
void fd_video_stop(void);
/* true khi dang tim / tai / phat / tam dung (giu man hinh sang). */
bool fd_video_is_active(void);
int fd_video_state(void);
int fd_video_progress(void);   /* 5.7.10: % da tai .fdv khi dang tai (0..100), -1 = khong biet */
int fd_video_clip_count(void);
int fd_video_clip_index(void);   /* clip dang tai / phat, -1 = chua */
bool fd_video_clip_text(int idx, char *out, size_t cap);
bool fd_video_clip_title(int idx, char *out, size_t cap);
bool fd_video_err(char *out, size_t cap);   /* false = khong co loi */

/* Chi task LVGL: khung moi nhat da giai ma (RGB565 little-endian, FD_VIDEO_W x FD_VIDEO_H, khop LV_COLOR_FORMAT_RGB565),
 * NULL = chua co hinh (an lop video). *seq doi khi co khung moi. Khung tra ve giu nguyen toi lan goi sau. */
const uint8_t *fd_video_frame_take(uint32_t *seq);
/* Chi task LVGL, sau khi da xoa / an lop hien thi: fd_video_stop + xoa danh sach clip + giai phong bo dem khung. */
void fd_video_release(void);

#ifdef __cplusplus
}
#endif
