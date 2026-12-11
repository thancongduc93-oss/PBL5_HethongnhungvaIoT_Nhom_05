idf_component_register(SRCS "button_gpio.c" "iot_button.c"
                        INCLUDE_DIRS include
                        PRIV_REQUIRES driver esp_timer esp_driver_gpio)
