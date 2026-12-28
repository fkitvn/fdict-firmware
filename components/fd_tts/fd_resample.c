#include "fd_resample.h"
#include <math.h>
#include <stdbool.h>
#include <string.h>

/* 2 pha: mau ra m o vi tri vao x = 1.5 m -> phan nguyen i = 3m/2, phan le 0 hoac 0.5.
 * Nhip j (0..63) nhan mau vao i + j - (HALF - 1). */
static float s_tab[2][FD_RS_TAPS];
static bool s_tab_ok;

static void make_tables(void)
{
    const double fc = 0.29;   /* chu ky / mau vao 24 kHz -> ~6.96 kHz (Nyquist ra 8 kHz) */
    for (int ph = 0; ph < 2; ph++) {
        double sum = 0;
        for (int j = 0; j < FD_RS_TAPS; j++) {
            double t = (double)(j - (FD_RS_HALF - 1)) - 0.5 * ph;
            double x = 2.0 * fc * t;
            double sinc = fabs(x) < 1e-12 ? 1.0 : sin(M_PI * x) / (M_PI * x);
            double u = t / FD_RS_HALF;   /* -1..1 */
            double w = fabs(u) >= 1.0 ? 0.0 : 0.42 + 0.5 * cos(M_PI * u) + 0.08 * cos(2.0 * M_PI * u);
            double k = 2.0 * fc * sinc * w;
            s_tab[ph][j] = (float)k;
            sum += k;
        }
        for (int j = 0; j < FD_RS_TAPS; j++) s_tab[ph][j] = (float)(s_tab[ph][j] / sum);   /* DC = 1 */
    }
    s_tab_ok = true;
}

void fd_rs_init(fd_rs_t *rs, float gain)
{
    if (!s_tab_ok) make_tables();
    memset(rs, 0, sizeof(*rs));
    rs->n = FD_RS_HALF - 1;             /* mau "-31..-1" = 0 */
    rs->base = -(FD_RS_HALF - 1);
    rs->gain = gain;
}

static int16_t to_i16(float v)
{
    if (v > 32767.0f) return 32767;
    if (v < -32768.0f) return -32768;
    return (int16_t)lrintf(v);
}

/* Tinh cac mau ra co du cua so (toi da mau vao chi so 'limit'); xoa lich su khong con dung. */
static size_t drain(fd_rs_t *rs, int64_t limit, int16_t *out, size_t cap)
{
    size_t k = 0;
    const int64_t have_end = rs->base + rs->n;   /* chi so vao dau tien CHUA co */
    while (k < cap) {
        int64_t i = (3 * rs->m) >> 1;
        int ph = (int)((3 * rs->m) & 1);
        if (i > limit || i + FD_RS_HALF >= have_end) break;
        const float *x = &rs->buf[i - (FD_RS_HALF - 1) - rs->base];
        const float *h = s_tab[ph];
        float acc = 0.0f;
        for (int j = 0; j < FD_RS_TAPS; j++) acc += x[j] * h[j];
        out[k++] = to_i16(acc * rs->gain);
        rs->m++;
    }
    int64_t keep_from = ((3 * rs->m) >> 1) - (FD_RS_HALF - 1);
    int drop = (int)(keep_from - rs->base);
    if (drop > 0) {
        if (drop > rs->n) drop = rs->n;
        memmove(rs->buf, rs->buf + drop, (size_t)(rs->n - drop) * sizeof(float));
        rs->n -= drop;
        rs->base += drop;
    }
    return k;
}

size_t fd_rs_push(fd_rs_t *rs, const float *in, size_t n, int16_t *out, size_t cap)
{
    size_t k = 0;
    while (n) {
        size_t room = (size_t)(FD_RS_BUF - rs->n);
        size_t c = n < room ? n : room;
        if (!c) break;   /* khong xay ra: drain luon giai phong cho */
        memcpy(rs->buf + rs->n, in, c * sizeof(float));
        rs->n += (int)c;
        rs->total += (int64_t)c;
        in += c;
        n -= c;
        k += drain(rs, INT64_MAX, out + k, cap - k);
    }
    return k;
}

size_t fd_rs_flush(fd_rs_t *rs, int16_t *out, size_t cap)
{
    int pad = FD_RS_HALF + 1;
    if (rs->n + pad > FD_RS_BUF) pad = FD_RS_BUF - rs->n;
    memset(rs->buf + rs->n, 0, (size_t)pad * sizeof(float));
    rs->n += pad;
    return drain(rs, rs->total - 1, out, cap);
}
