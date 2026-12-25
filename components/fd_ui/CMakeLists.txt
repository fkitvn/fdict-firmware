idf_component_register(SRCS "scr_shadow.c" "scr_spell.c" "img_tile_spell.c" "scr_game.c" "img_tile_game.c" "img_game_basket.c" "img_game_paw.c" "img_game_check.c" "img_game_joystick.c" "img_game_zap.c" "img_game_robot.c" "img_game_video.c" "scr_assistant.c" "scr_assistant_setup.c" "img_game_clock.c" "img_trophy.c" "scr_deck.c" "scr_practice.c" "ui_nav.c" "ui_widgets.c" "scr_home.c" "scr_settings.c" "scr_wifi.c" "scr_about.c" "scr_rotation.c" "scr_brightness.c" "scr_volume.c" "scr_timeout.c" "scr_deepsleep.c" "scr_lang.c" "ui_quick.c" "img_rotate.c" "img_logo.c" "img_logo_full.c" "ui_splash.c" "img_ok_hand.c" "img_sun.c" "img_sleep.c" "img_contrast.c" "img_tile_flashcard.c" "img_tile_study.c" "img_tile_sync.c" "img_tile_stats.c" "img_tile_settings.c" "img_tile_sentence.c" "img_tile_wordtype.c" "img_tile_cloze.c" "img_tile_dict.c" "img_tile_listen.c" "img_tile_repeat.c" "fd_sleep.c" "scr_sentence.c" "scr_listen.c" "scr_sync.c" "scr_stats.c" "scr_flashcard.c" "fd_t9kb.c" "fd_telex.c" "scr_pin.c" "fd_pin.c" "ui_ota.c" "scr_pair.c" "scr_warranty.c" "scr_phone_qr.c" "scr_mictest.c" "scr_devmode.c" "scr_btntest.c" "scr_sync_mcq.c" "scr_dict.c" "fd_font_batt_11.c"
                    INCLUDE_DIRS "include"
                    PRIV_INCLUDE_DIRS "."
                    REQUIRES fd_berry fd_i18n fd_tts fd_store fd_display fd_fonts fd_events fd_net lvgl__lvgl esp_system esp_app_format esp_hw_support heap nvs_flash fd_audio esp_timer esp_wifi esp_driver_gpio board_fnk0104b fd_power spi_flash esp_psram mbedtls fd_ota fd_voice fd_assist fd_video app_update bootloader_support esp_http_client ulp)

set(ulp_app_name ulp_tap)
set(ulp_riscv_sources "ulp/tap_wake.c")
set(ulp_exp_dep_srcs "fd_sleep.c")
ulp_embed_binary(${ulp_app_name} "${ulp_riscv_sources}" "${ulp_exp_dep_srcs}")
