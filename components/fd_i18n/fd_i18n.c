#include "fd_i18n.h"
#include <string.h>
#include "esp_log.h"
#include "nvs.h"

static const char *TAG = "fd_i18n";
static const char *const CODE[FD_LANG_COUNT] = {"vi", "en", "fr"};
static const char *const NAME[FD_LANG_COUNT] = {"Ti\u1ebfng Vi\u1ec7t", "English", "Fran\u00e7ais"};
static fd_lang_t s_lang = FD_LANG_VI;

void fd_i18n_init(void)
{
    lv_i18n_init(lv_i18n_language_pack);
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READONLY, &h) == ESP_OK) {
        char v[8] = {0};
        size_t n = sizeof(v);
        if (nvs_get_str(h, "lang", v, &n) == ESP_OK) {
            for (int i = 0; i < FD_LANG_COUNT; i++) {
                if (!strcmp(v, CODE[i])) s_lang = (fd_lang_t)i;
            }
        }
        nvs_close(h);
    }
    lv_i18n_set_locale(CODE[s_lang]);
    ESP_LOGI(TAG, "lang: %s", CODE[s_lang]);
}

fd_lang_t fd_i18n_get_lang(void) { return s_lang; }

void fd_i18n_set_lang(fd_lang_t lang)
{
    if ((unsigned)lang >= FD_LANG_COUNT) return;
    s_lang = lang;
    lv_i18n_set_locale(CODE[lang]);
    nvs_handle_t h;
    if (nvs_open("fd", NVS_READWRITE, &h) == ESP_OK) {
        nvs_set_str(h, "lang", CODE[lang]);
        nvs_commit(h);
        nvs_close(h);
    }
    ESP_LOGI(TAG, "lang -> %s", CODE[lang]);
}

const char *fd_i18n_lang_name(fd_lang_t lang)
{
    return (unsigned)lang < FD_LANG_COUNT ? NAME[lang] : "?";
}

const char *fd_i18n_feat(const char *id, const char *fallback)
{
    const char *key = NULL;
    if (id) {
        if (!strcmp(id, "timer")) key = "FEAT_TIMER";
        else if (!strcmp(id, "shadow")) key = "SHADOW";
        else if (!strcmp(id, "catch")) key = "FEAT_CATCH";
        else if (!strcmp(id, "balloon-pop")) key = "FEAT_BALLOON";
        else if (!strcmp(id, "true-false")) key = "FEAT_TRUE";
        else if (!strcmp(id, "assistant")) key = "FEAT_AI";
    }
    if (key) {
        const char *t = lv_i18n_get_text(key);
        if (t && t[0] && strcmp(t, key)) return t;
    }
    if (fallback && fallback[0]) return fallback;
    return id ? id : "";
}

const char *fd_i18n_feat_loc(const char *id, const char (*loc)[48], const char *fallback)
{
    fd_lang_t l = fd_i18n_get_lang();
    if (loc && (unsigned)l < FD_LANG_COUNT && loc[l][0]) return loc[l];
    return fd_i18n_feat(id, fallback);
}
