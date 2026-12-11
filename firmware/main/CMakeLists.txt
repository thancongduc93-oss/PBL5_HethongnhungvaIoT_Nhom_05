set(srcs "app_main.c"
         "player_state.c"
         "audio_player.c"
         "led_controller.c"
         "btn_input.c"
         "app_pm.c")
set(include_dirs "include")

idf_component_register(SRCS "${srcs}"
                       INCLUDE_DIRS "${include_dirs}"
                       REQUIRES esp_rainmaker rmaker_app_network rmaker_app_insights esp_insights esp_diagnostics
                                light_driver button app_storage nvs_flash esp_wifi esp_pm esp_timer
                                esp_driver_i2s esp_driver_i2c esp_driver_spi esp_driver_sdspi esp_driver_gpio
                                fatfs sdmmc)

if(CONFIG_ESP_INSIGHTS_ENABLED)
    target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_log")
endif()
