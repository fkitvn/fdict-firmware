idf_component_register(SRCS "fd_assist.c"
                    INCLUDE_DIRS "include"
                    REQUIRES esp_timer esp_system freertos heap
                    PRIV_REQUIRES fd_audio fd_net fd_ota esp-tls esp_wifi mbedtls nvs_flash)
