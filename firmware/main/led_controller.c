#include "led_controller.h"

#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "light_driver.h"
#include "board_beatbox_c3.h"
#include "player_state.h"

static const char *TAG = "led_ctrl";

static QueueHandle_t s_beat_queue = NULL;

static volatile bool s_alert_active = false;
static volatile uint8_t s_alert_r = 0;
static volatile uint8_t s_alert_g = 0;
static volatile uint8_t s_alert_b = 0;
static volatile int s_alert_toggles = 0;

/* Pure-RAM HSV to RGB conversion (avoids NVS flash writes inside animation loop) */
static void hsv_to_rgb(uint16_t hue, uint8_t sat, uint8_t val, uint8_t *r, uint8_t *g, uint8_t *b)
{
    hue %= 360;
    if (sat > 100) sat = 100;
    if (val > 100) val = 100;

    uint16_t hi = (hue / 60) % 6;
    uint16_t f = (100 * hue) / 60 - 100 * hi;
    uint16_t p = val * (100 - sat) / 100;
    uint16_t q = val * (10000 - f * sat) / 10000;
    uint16_t t = val * (10000 - sat * (100 - f)) / 10000;

    uint16_t rr = 0, gg = 0, bb = 0;
    switch (hi) {
        case 0: rr = val; gg = t;   bb = p;   break;
        case 1: rr = q;   gg = val; bb = p;   break;
        case 2: rr = p;   gg = val; bb = t;   break;
        case 3: rr = p;   gg = q;   bb = val; break;
        case 4: rr = t;   gg = p;   bb = val; break;
        case 5: rr = val; gg = p;   bb = q;   break;
    }
    *r = (uint8_t)(rr * 255 / 100);
    *g = (uint8_t)(gg * 255 / 100);
    *b = (uint8_t)(bb * 255 / 100);
}

void led_controller_post_beat(float energy_norm, bool is_beat)
{
    if (!s_beat_queue) {
        return;
    }
    beat_event_t ev = {
        .energy_norm = energy_norm,
        .is_beat = is_beat,
    };
    xQueueOverwrite(s_beat_queue, &ev);
}

void led_controller_flash_alert(uint8_t r, uint8_t g, uint8_t b, int blinks)
{
    if (blinks <= 0) {
        return;
    }
    s_alert_r = r;
    s_alert_g = g;
    s_alert_b = b;
    s_alert_toggles = blinks * 2;
    s_alert_active = true;
}

static void render_beat_sync_frame(uint8_t frame[BEATBOX_LED_NUM][3],
                                   const player_status_t *st,
                                   float level, int peak_led, uint16_t beat_hue)
{
    for (int i = 0; i < BEATBOX_LED_NUM; i++) {
        float pix_scale = 0.0f;
        if ((float)(i + 1) <= level) {
            pix_scale = 1.0f;
        } else if ((float)i < level) {
            pix_scale = level - (float)i;
        }

        if (pix_scale > 0.0f) {
            uint8_t val = (uint8_t)((float)st->led_brightness * (0.20f + 0.80f * pix_scale));
            if (val < 3 && st->led_brightness >= 5) val = 3;
            uint16_t h = st->beat_use_custom_color
                         ? st->led_hue
                         : (uint16_t)((beat_hue + i * 28) % 360);
            uint8_t s = st->beat_use_custom_color ? st->led_saturation : 100;
            hsv_to_rgb(h, s, val, &frame[i][0], &frame[i][1], &frame[i][2]);
        }
    }

    /* Falling peak dot highlight */
    if (peak_led >= 0 && peak_led < BEATBOX_LED_NUM) {
        uint16_t ph = st->beat_use_custom_color
                      ? st->led_hue
                      : (uint16_t)((beat_hue + peak_led * 28 + 120) % 360);
        uint8_t ps = st->beat_use_custom_color ? (st->led_saturation / 2) : 60;
        hsv_to_rgb(ph, ps, st->led_brightness,
                   &frame[peak_led][0], &frame[peak_led][1], &frame[peak_led][2]);
    }
}

static void led_controller_task(void *arg)
{
    (void)arg;
    player_status_t st;
    beat_event_t ev = {0};

    uint16_t rainbow_hue = 0;
    uint16_t beat_hue = 0;
    float envelope = 0.0f;
    float peak_pos = 0.0f;
    float frozen_level = 4.0f;
    int frozen_peak_led = 4;
    uint16_t frozen_beat_hue = 0;

    uint8_t frame[BEATBOX_LED_NUM][3];
    uint8_t last_frame[BEATBOX_LED_NUM][3];
    memset(last_frame, 0xFF, sizeof(last_frame)); /* Force first refresh */

    while (1) {
        if (s_alert_active) {
            if (s_alert_toggles > 0) {
                bool on = (s_alert_toggles % 2 == 0);
                uint8_t ar = on ? s_alert_r : 0;
                uint8_t ag = on ? s_alert_g : 0;
                uint8_t ab = on ? s_alert_b : 0;
                light_driver_set_rgb(ar, ag, ab);
                memset(last_frame, 0xFF, sizeof(last_frame));
                s_alert_toggles--;
                vTaskDelay(pdMS_TO_TICKS(140));
                continue;
            }
            s_alert_active = false;
        }

        player_state_get_status(&st);

        bool beat_hit = false;
        if (xQueueReceive(s_beat_queue, &ev, 0) == pdTRUE) {
            if (ev.energy_norm > envelope) {
                envelope = ev.energy_norm;
            }
            if (ev.is_beat) {
                beat_hit = true;
                envelope = 100.0f;
                if (!st.beat_use_custom_color) {
                    beat_hue = (beat_hue + 47) % 360;
                }
            }
        }

        envelope *= 0.84f;
        if (envelope < 0.5f) {
            envelope = 0.0f;
        }

        memset(frame, 0, sizeof(frame));

        if (!st.led_power) {
            /* Keep frame cleared (0, 0, 0) */
        } else if (st.led_mode == LED_MODE_CHILL) {
            if (st.is_playing) {
                /* Music-reactive Chill: chosen hue pulses vividly from center outward with beat energy */
                float base_scale = 0.22f + 0.78f * (envelope / 100.0f);
                for (int i = 0; i < BEATBOX_LED_NUM; i++) {
                    float dist_center = fabsf((float)i - 3.5f) / 3.5f;
                    float pix_scale = base_scale * (1.0f - 0.35f * dist_center * (1.0f - envelope / 100.0f));
                    uint8_t val = (uint8_t)((float)st.led_brightness * pix_scale);
                    if (val < 4 && st.led_brightness >= 5) val = 4;
                    hsv_to_rgb(st.led_hue, st.led_saturation, val, &frame[i][0], &frame[i][1], &frame[i][2]);
                }
            } else {
                uint8_t r = 0, g = 0, b = 0;
                hsv_to_rgb(st.led_hue, st.led_saturation, st.led_brightness, &r, &g, &b);
                for (int i = 0; i < BEATBOX_LED_NUM; i++) {
                    frame[i][0] = r;
                    frame[i][1] = g;
                    frame[i][2] = b;
                }
            }
        } else if (st.led_mode == LED_MODE_RAINBOW) {
            rainbow_hue = (rainbow_hue + (beat_hit ? 18 : 4)) % 360;
            if (st.is_playing) {
                /* Music-reactive Rainbow: 8-LED rainbow wave pulses brightness & ripples with beat */
                float pulse = 0.22f + 0.78f * (envelope / 100.0f);
                for (int i = 0; i < BEATBOX_LED_NUM; i++) {
                    uint16_t h = (rainbow_hue + (uint16_t)(i * (360 / BEATBOX_LED_NUM))) % 360;
                    float wave = 0.78f + 0.22f * sinf((float)i * 0.9f + (float)rainbow_hue * 0.08f);
                    uint8_t val = (uint8_t)((float)st.led_brightness * pulse * wave);
                    if (val < 4 && st.led_brightness >= 5) val = 4;
                    hsv_to_rgb(h, 100, val, &frame[i][0], &frame[i][1], &frame[i][2]);
                }
            } else {
                for (int i = 0; i < BEATBOX_LED_NUM; i++) {
                    uint16_t h = (rainbow_hue + (uint16_t)(i * (360 / BEATBOX_LED_NUM))) % 360;
                    hsv_to_rgb(h, 100, st.led_brightness, &frame[i][0], &frame[i][1], &frame[i][2]);
                }
            }
        } else {
            /* LED_MODE_BEAT_SYNC */
            if (st.is_playing) {
                float level = (envelope / 100.0f) * (float)BEATBOX_LED_NUM;
                if (level > (float)BEATBOX_LED_NUM) level = (float)BEATBOX_LED_NUM;
                if (level < 1.0f) level = 1.0f; /* Keep base pixel dimly lit */

                float top_idx = level - 1.0f;
                if (top_idx > peak_pos) {
                    peak_pos = top_idx;
                } else {
                    peak_pos -= 0.18f;
                    if (peak_pos < 0.0f) peak_pos = 0.0f;
                }

                int peak_led = (int)(peak_pos + 0.5f);
                if (peak_led >= BEATBOX_LED_NUM) peak_led = BEATBOX_LED_NUM - 1;

                frozen_level = level;
                frozen_peak_led = peak_led;
                frozen_beat_hue = beat_hue;
                render_beat_sync_frame(frame, &st, level, peak_led, beat_hue);
            } else {
                /* Paused in Beat Sync: freeze last Beat Sync bar & colors in place */
                render_beat_sync_frame(frame, &st, frozen_level, frozen_peak_led, frozen_beat_hue);
            }
        }

        if (memcmp(frame, last_frame, sizeof(frame)) != 0) {
            light_driver_set_pixels_rgb(frame, BEATBOX_LED_NUM);
            memcpy(last_frame, frame, sizeof(frame));
        }

        vTaskDelay(pdMS_TO_TICKS((!st.led_power && !s_alert_active) ? 100 : 33));
    }
}

esp_err_t led_controller_init(void)
{
    s_beat_queue = xQueueCreate(1, sizeof(beat_event_t));
    if (!s_beat_queue) {
        return ESP_ERR_NO_MEM;
    }

    light_driver_config_t driver_cfg = {
        .gpio_strip = BEATBOX_LED_GPIO,
        .max_leds = BEATBOX_LED_NUM,
        .fade_period_ms = BEATBOX_LED_FADE_MS,
        .blink_period_ms = BEATBOX_LED_BLINK_MS,
    };
    esp_err_t err = light_driver_init(&driver_cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "light_driver_init failed: %s", esp_err_to_name(err));
        return err;
    }

    light_driver_set_rgb(0, 32, 64);

    BaseType_t ret = xTaskCreate(led_controller_task, "led_task", 4096, NULL, 5, NULL);
    if (ret != pdPASS) {
        return ESP_ERR_NO_MEM;
    }

    ESP_LOGI(TAG, "WS2812 LED controller ready on GPIO %d (%d LEDs)",
             BEATBOX_LED_GPIO, BEATBOX_LED_NUM);
    return ESP_OK;
}
