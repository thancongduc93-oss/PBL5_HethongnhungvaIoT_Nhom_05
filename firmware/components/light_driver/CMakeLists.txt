idf_component_register(SRCS "./light_driver.c"
                    INCLUDE_DIRS "." "./include"
                    REQUIRES app_storage log freertos esp_driver_gpio espressif__led_strip
)
