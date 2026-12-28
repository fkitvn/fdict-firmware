# TTS tieng Anh tren may: SVOX Pico (Apache-2.0, pico/lib/NOTICE).
# 23/10: tai nguyen en-US KHONG con nhung trong app: tools/mk_voice.py dong goi -> build/voice.bin, nap vao phan vung
# 'voice' (partitions.csv); fd_tts.c mmap phan vung (khong sao chep). `idf.py flash` nap ca voice.bin.
# 5.8.4 (dev): tieng Anh doc bang sanoTTS en-hfc-26k (components/snt_tiny, MIT runtime) + G2P espeak-ng en-us
# (components/espeak_ng, GPL-3.0): fd_g2p.c, fd_tts_sano.c (task rieng, stack 64 KB PSRAM), fd_resample.c (24k->16k).
# Loi -> tu dong Pico; tieng Phap van Pico.
file(GLOB PICO_SRCS "${CMAKE_CURRENT_LIST_DIR}/pico/lib/*.c")
# 5.8.4: FD_VOICE_LANG (CACHE, -DFD_VOICE_LANG=fr) chi khac voice.bin; app OTA dung chung mot ban build (mac dinh en).
# Chi khi build rieng voi -DFD_VOICE_LANG=fr: khong bien dich fd_g2p/fd_tts_sano/fd_resample, khong keo espeak_ng/snt_tiny
# (FD_TTS_HAS_SANO=0 -> fd_tts.c chi dung Pico). Mac dinh / en: FD_TTS_HAS_SANO=1 nhu ban da thu.
set(FD_TTS_SRCS "fd_tts.c" ${PICO_SRCS})
set(FD_TTS_PRIV_REQ freertos)
set(FD_TTS_HAS_SANO 1)
if(FD_VOICE_LANG STREQUAL "fr")
    set(FD_TTS_HAS_SANO 0)
else()
    list(APPEND FD_TTS_SRCS "fd_g2p.c" "fd_tts_sano.c" "fd_resample.c")
    list(APPEND FD_TTS_PRIV_REQ espeak_ng snt_tiny)
endif()
idf_component_register(SRCS ${FD_TTS_SRCS}
                    INCLUDE_DIRS "include"
                    PRIV_INCLUDE_DIRS "pico/lib" "."
                    REQUIRES esp_timer heap esp_partition esp_rom
                    PRIV_REQUIRES ${FD_TTS_PRIV_REQ})
target_compile_definitions(${COMPONENT_LIB} PRIVATE FD_TTS_HAS_SANO=${FD_TTS_HAS_SANO})
# Ma Pico cu (chi pico/lib/*.c, khong ap dung cho fd_tts.c): tat 5 canh bao da biet, khong sua logic thu vien
set_source_files_properties(${PICO_SRCS} PROPERTIES COMPILE_OPTIONS
    "-Wno-implicit-fallthrough;-Wno-stringop-overflow;-Wno-varargs;-Wno-unused-but-set-variable;-Wno-unused-function")
