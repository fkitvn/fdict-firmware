idf_component_register(SRCS "fd_video.c"
                    INCLUDE_DIRS "include"
                    REQUIRES fd_ota fd_audio
                    PRIV_REQUIRES esp_timer heap freertos)
