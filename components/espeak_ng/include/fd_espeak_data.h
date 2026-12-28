#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Mot file du lieu espeak-ng nhung trong app: duong dan tuong doi trong espeak-ng-data/, [start, end). */
typedef struct {
    const char *path;
    const uint8_t *start;
    const uint8_t *end;
} fd_espeak_file_t;

/* 14 file espeak-ng-data tieng Anh (phontab, phonindex, phondata, intonations, en_dict, lang/gmw/en*). */
const fd_espeak_file_t *fd_espeak_data_files(size_t *count);

/* Gan VFS chi doc tai base_path (vd "/espeak") phuc vu cac file tren tu flash (khong ghi LittleFS).
 * Sau do: espeak_ng_InitializePath(base_path). Goi nhieu lan duoc. */
esp_err_t fd_espeak_vfs_mount(const char *base_path);

#ifdef __cplusplus
}
#endif
