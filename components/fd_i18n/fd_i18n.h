#pragma once
/* Ngon ngu giao dien (vi/en/fr) tren nen lv_i18n. Chuoi giao dien: _("SETTINGS") -> ban dich theo ngon ngu hien tai.
 * Ngon ngu luu NVS fd/lang ("vi" | "en" | "fr"), mac dinh "vi". */
#include "lv_i18n.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { FD_LANG_VI = 0, FD_LANG_EN, FD_LANG_FR, FD_LANG_COUNT } fd_lang_t;

/* Goi 1 lan luc khoi dong, sau nvs_flash_init va TRUOC khi dung UI: lv_i18n_init + locale da luu. */
void fd_i18n_init(void);
fd_lang_t fd_i18n_get_lang(void);
/* Doi ngon ngu + luu NVS. Man hinh can dung lai de cap nhat chu (ui_nav_refresh). */
void fd_i18n_set_lang(fd_lang_t lang);
/* Ten ngon ngu bang chinh ngon ngu do ("Tieng Viet" / "English" / "Francais"), khong dich. */
const char *fd_i18n_lang_name(fd_lang_t lang);
/* Ten tinh nang theo ngon ngu may. Khong co ban dich thi dung ten trong goi. */
const char *fd_i18n_feat(const char *id, const char *fallback);
/* 5.7.4: ten tinh nang theo ngon ngu may. Uu tien ten i18n trong manifest (loc[FD_LANG_*]),
 * roi ban dich san trong firmware (FEAT_*), cuoi cung ten trong goi. loc co the NULL. */
const char *fd_i18n_feat_loc(const char *id, const char (*loc)[48], const char *fallback);

#ifdef __cplusplus
}
#endif
