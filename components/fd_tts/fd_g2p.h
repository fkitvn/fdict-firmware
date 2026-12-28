#pragma once
/* G2P tieng Anh tren may cho giong sanoTTS en-hfc-26k: espeak-ng (giong "en-us") -> IPA -> ma phoneme Piper.
 * Lam y het piper-tts 1.9.2 (espeakbridge + phonemize_espeak): tach cau theo ma ket thuc menh de cua espeak,
 * giu dau cau . , ? ! : ; , bo the doi ngon ngu "(xx)", NFD, gop nguyen am doi (aɪ aʊ ɔɪ eɪ oʊ),
 * BOS(1) ... EOS(2), KHONG chen pad (0) giua cac phoneme.
 * Khong an toan da luong: chi goi tu 1 task (fd_tts_sano worker, stack >= 48 KB vi espeak). */
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Khoi tao espeak-ng voi thu muc du lieu (vd "/data/espeak-ng-data"), chon giong "en-us". 0 = OK. */
int fd_g2p_init(const char *data_dir);
/* Phien am ca van ban: cac cau noi tiep nhau trong ids, moi cau BOS(1) ... EOS(2), toi da sent_max id/cau
 * (cau dai hon bi cat bot phoneme cuoi), tong toi da cap. Cau khong co phoneme bi bo. Tra ve tong so id
 * (0 = khong co gi de doc, < 0 = loi); *n_sent = so cau. */
int fd_g2p_text(const char *text, int32_t *ids, int cap, int sent_max, int *n_sent);

#ifdef __cplusplus
}
#endif
