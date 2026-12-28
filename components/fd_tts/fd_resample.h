#pragma once
/* Doi tan so lay mau 24 kHz -> 16 kHz (3:2), loc windowed-sinc (Blackman, 64 nhip/pha, cat ~7 kHz),
 * co trang thai: day tung khoi float, nhan int16 lien mach giua cac khoi. Khong cap phat bo nho. */
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FD_RS_HALF  32                     /* nhip moi ben */
#define FD_RS_TAPS  (2 * FD_RS_HALF)
#define FD_RS_BUF   (FD_RS_TAPS + 512)     /* lich su + 1 khoi vao toi da 512 mau */

typedef struct {
    float buf[FD_RS_BUF];
    int n;            /* so mau dang co trong buf */
    int64_t base;     /* chi so tuyet doi (dau vao) cua buf[0] */
    int64_t m;        /* chi so mau ra tiep theo */
    int64_t total;    /* so mau vao that da day */
    float gain;
} fd_rs_t;

/* gain: he so nhan truoc khi doi sang int16 (vd 32767 cho PCM [-1, 1]). */
void fd_rs_init(fd_rs_t *rs, float gain);
/* Day n mau 24 kHz, ghi toi da cap mau 16 kHz vao out; tra ve so mau ra. Moi lan nen day <= 512 mau
 * (khoi lon hon duoc tu chia); cap nen >= n * 2 / 3 + 2. */
size_t fd_rs_push(fd_rs_t *rs, const float *in, size_t n, int16_t *out, size_t cap);
/* Het dau vao: xa phan duoi bo loc. Tra ve so mau ra (<= FD_RS_HALF). */
size_t fd_rs_flush(fd_rs_t *rs, int16_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
