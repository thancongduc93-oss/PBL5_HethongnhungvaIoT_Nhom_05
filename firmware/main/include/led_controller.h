#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float energy_norm;  /* 0.0 .. 100.0 RMS normalized */
    bool is_beat;       /* Adaptive peak trigger */
} beat_event_t;

esp_err_t led_controller_init(void);
void led_controller_post_beat(float energy_norm, bool is_beat);
void led_controller_flash_alert(uint8_t r, uint8_t g, uint8_t b, int blinks);

#ifdef __cplusplus
}
#endif
