# 5.8.4: build rieng voi -DFD_VOICE_LANG=fr -> component rong (khong bien dich, khong nhung du lieu tieng Anh).
if(FD_VOICE_LANG STREQUAL "fr")
    idf_component_register()
    return()
endif()

# sanoTTS "tiny" runtime (snt_tiny.c/.h, MIT - LICENSE.MIT, (c) 2026 Ampixa) + giong en-hfc-26k (tiny_f16.bin, 53,254 B).
# Nguon: https://github.com/Ampixa/sanoTTS (commit fda16d2), mcu/src + mcu/include + mcu/models/en-hfc-26k.
# Model nhung trong app (EMBED_FILES, doc tai cho tu flash, khong sao chep) -> OTA mang theo, khong doi partitions.csv.
# GIAY PHEP MODEL: repo/model gan nhan GPL-3.0; dung thuong mai can hoi Ampixa (ashish@ampixa.com) - xem NOTICE.md.
idf_component_register(SRCS "snt_tiny.c" "snt_tiny_model.c"
                    INCLUDE_DIRS "include"
                    EMBED_FILES "models/en-hfc-26k/tiny_f16.bin")
# Vong lap float/FFT nong: -O2 thay -Os cua du an.
target_compile_options(${COMPONENT_LIB} PRIVATE -O2)
