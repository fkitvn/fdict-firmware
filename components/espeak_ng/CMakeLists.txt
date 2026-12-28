# 5.8.4: build rieng voi -DFD_VOICE_LANG=fr -> component rong (khong bien dich, khong nhung du lieu tieng Anh).
if(FD_VOICE_LANG STREQUAL "fr")
    idf_component_register()
    return()
endif()

# espeak-ng 1.52.0 (GPL-3.0-or-later, COPYING) - chi bo chuyen chu -> phien am (G2P), KHONG co bo tong hop am.
# Nguon: https://github.com/espeak-ng/espeak-ng (tag 1.52.0), cach port theo sanoTTS (mcu/ports/esp32s3/firmware).
# Thay doi cua FDict: config.h (tat USE_*), speech.c (check_data_path chap nhan <path>/phontab;
# them espeak_TextToPhonemesWithTerminator nhu ban cua Piper), dictionary.c (am noi ';' -> ʲ nhu ban 1.52.0.1 cua Piper),
# port/endian.h, fd_espeak_data.c, fd_espeak_vfs.c, linker.lf.
# 14 file espeak-ng-data tieng Anh nhung trong app (EMBED_FILES) -> OTA mang theo, khong doi partitions.csv;
# doc qua VFS chi doc fd_espeak_vfs.c (khong giai nen ra LittleFS).
set(ESPEAK_SRCS
    "libespeak-ng/common.c" "libespeak-ng/mnemonics.c" "libespeak-ng/error.c" "libespeak-ng/ieee80.c"
    "libespeak-ng/compiledata.c" "libespeak-ng/compiledict.c"
    "libespeak-ng/dictionary.c" "libespeak-ng/encoding.c" "libespeak-ng/intonation.c"
    "libespeak-ng/langopts.c" "libespeak-ng/numbers.c" "libespeak-ng/phoneme.c"
    "libespeak-ng/phonemelist.c" "libespeak-ng/readclause.c" "libespeak-ng/setlengths.c"
    "libespeak-ng/soundicon.c" "libespeak-ng/spect.c" "libespeak-ng/ssml.c"
    "libespeak-ng/synthdata.c" "libespeak-ng/synthesize.c" "libespeak-ng/tr_languages.c"
    "libespeak-ng/translate.c" "libespeak-ng/translateword.c" "libespeak-ng/voices.c"
    "libespeak-ng/wavegen.c" "libespeak-ng/speech.c" "libespeak-ng/espeak_api.c"
    "ucd-tools/case.c" "ucd-tools/categories.c" "ucd-tools/ctype.c"
    "ucd-tools/proplist.c" "ucd-tools/scripts.c" "ucd-tools/tostring.c")
set(ESPEAK_DATA "${CMAKE_CURRENT_LIST_DIR}/espeak-ng-data")
idf_component_register(SRCS ${ESPEAK_SRCS} "fd_espeak_data.c" "fd_espeak_vfs.c"
                    INCLUDE_DIRS "include"
                    PRIV_INCLUDE_DIRS "." "port" "libespeak-ng" "ucd-tools/include"
                    REQUIRES vfs freertos
                    LDFRAGMENTS "linker.lf"
                    EMBED_FILES "${ESPEAK_DATA}/phontab" "${ESPEAK_DATA}/phonindex" "${ESPEAK_DATA}/phondata"
                                "${ESPEAK_DATA}/intonations" "${ESPEAK_DATA}/en_dict"
                                "${ESPEAK_DATA}/lang/gmw/en" "${ESPEAK_DATA}/lang/gmw/en-029"
                                "${ESPEAK_DATA}/lang/gmw/en-GB-scotland" "${ESPEAK_DATA}/lang/gmw/en-GB-x-gbclan"
                                "${ESPEAK_DATA}/lang/gmw/en-GB-x-gbcwmd" "${ESPEAK_DATA}/lang/gmw/en-GB-x-rp"
                                "${ESPEAK_DATA}/lang/gmw/en-Shaw" "${ESPEAK_DATA}/lang/gmw/en-US"
                                "${ESPEAK_DATA}/lang/gmw/en-US-nyc")
# Ma C cu cua espeak-ng (K&R, int->ptr ngam): ghim gnu11 (IDF mac dinh gnu23) va tat canh bao thu vien.
set_source_files_properties(${ESPEAK_SRCS} PROPERTIES COMPILE_OPTIONS "-std=gnu11;-w;-DHAVE_CONFIG_H")
