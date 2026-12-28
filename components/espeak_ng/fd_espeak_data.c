/* FDict: bang 14 file espeak-ng-data (chi tieng Anh) nhung trong app (EMBED_FILES) -> OTA mang theo.
 * fd_tts_sano giai nen 1 lan vao LittleFS /data/espeak-ng-data/. */
#include "fd_espeak_data.h"

#define FD_ED(sym) extern const uint8_t _binary_##sym##_start[]; extern const uint8_t _binary_##sym##_end[];
FD_ED(phontab)
FD_ED(phonindex)
FD_ED(phondata)
FD_ED(intonations)
FD_ED(en_dict)
FD_ED(en)
FD_ED(en_029)
FD_ED(en_GB_scotland)
FD_ED(en_GB_x_gbclan)
FD_ED(en_GB_x_gbcwmd)
FD_ED(en_GB_x_rp)
FD_ED(en_Shaw)
FD_ED(en_US)
FD_ED(en_US_nyc)
#undef FD_ED

#define FD_EF(path, sym) { path, _binary_##sym##_start, _binary_##sym##_end }
static const fd_espeak_file_t s_files[] = {
    FD_EF("phontab", phontab),
    FD_EF("phonindex", phonindex),
    FD_EF("phondata", phondata),
    FD_EF("intonations", intonations),
    FD_EF("en_dict", en_dict),
    FD_EF("lang/gmw/en", en),
    FD_EF("lang/gmw/en-029", en_029),
    FD_EF("lang/gmw/en-GB-scotland", en_GB_scotland),
    FD_EF("lang/gmw/en-GB-x-gbclan", en_GB_x_gbclan),
    FD_EF("lang/gmw/en-GB-x-gbcwmd", en_GB_x_gbcwmd),
    FD_EF("lang/gmw/en-GB-x-rp", en_GB_x_rp),
    FD_EF("lang/gmw/en-Shaw", en_Shaw),
    FD_EF("lang/gmw/en-US", en_US),
    FD_EF("lang/gmw/en-US-nyc", en_US_nyc),
};

const fd_espeak_file_t *fd_espeak_data_files(size_t *count)
{
    if (count) *count = sizeof(s_files) / sizeof(s_files[0]);
    return s_files;
}
