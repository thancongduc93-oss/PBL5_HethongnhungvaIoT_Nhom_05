#include "btn_input.h"

#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "esp_diagnostics.h"
#include "esp_insights.h"

#include "board_beatbox_c3.h"
#include "player_state.h"
#include "led_controller.h"
#include "app_pm.h"

static const char *TAG = "btn_input";

#define POLL_INTERVAL_MS        20
#define DEBOUNCE_TICKS          2       /* 40 ms */
#define LONG_PRESS_TICKS        35      /* 700 ms */
#define REPEAT_HOLD_TICKS       8       /* 160 ms */

static const gpio_num_t s_btn_gpios[4] = {
    BEATBOX_BTN_PLAY_GPIO,
    BEATBOX_BTN_NEXT_GPIO,
    BEATBOX_BTN_PREV_GPIO,
    BEATBOX_BTN_LED_GPIO,
};

static volatile bool s_ready = false;
static bool s_ignore_until_high[4] = {false};

static int8_t s_dim_direction = -1;

static void init_direct_buttons(void)
{
    for (int i = 0; i < 4; i++) {
        gpio_num_t pin = s_btn_gpios[i];
        gpio_reset_pin(pin);
        /* Clear ESP32-C3 USB_SERIAL_JTAG_DP_PULLUP (1.5k on GPIO19) before enabling standard pull-up */
        gpio_pullup_dis(pin);

        gpio_config_t cfg = {
            .pin_bit_mask = (1ULL << pin),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&cfg);
    }

    gpio_reset_pin(BEATBOX_BOOT_BTN_GPIO);
    gpio_config_t boot_cfg = {
        .pin_bit_mask = (1ULL << BEATBOX_BOOT_BTN_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&boot_cfg);

    esp_rom_delay_us(200);

    for (int i = 0; i < 4; i++) {
        gpio_num_t pin = s_btn_gpios[i];
        if (gpio_get_level(pin) == 0) {
            s_ignore_until_high[i] = true;
            ESP_LOGW(TAG, "Canh bao: Nut GPIO%d dang bi giu/cham GND luc khoi dong -> bo qua cho den khi nha",
                     (int)pin);
        } else {
            s_ignore_until_high[i] = false;
        }
    }
    s_ready = true;
}

static void handle_btn_short_press(int btn_idx)
{
    player_status_t st;
    gpio_num_t pin = s_btn_gpios[btn_idx];

    switch (btn_idx) {
        case BTN_IDX_PLAY_PAUSE:
            ESP_DIAG_EVENT("BUTTON", "Nut GPIO%d: Play/Pause", (int)pin);
            player_state_toggle_play(true);
            break;
        case BTN_IDX_NEXT:
            ESP_DIAG_EVENT("BUTTON", "Nut GPIO%d: Bai tiep theo (Next)", (int)pin);
            player_state_next_track(true);
            player_state_get_status(&st);
            if (!st.is_playing && st.sd_mounted && st.track_count > 0) {
                player_state_set_playing(true, true);
            }
            break;
        case BTN_IDX_PREV:
            ESP_DIAG_EVENT("BUTTON", "Nut GPIO%d: Bai truoc do (Prev)", (int)pin);
            player_state_prev_track(true);
            player_state_get_status(&st);
            if (!st.is_playing && st.sd_mounted && st.track_count > 0) {
                player_state_set_playing(true, true);
            }
            break;
        case BTN_IDX_LED_MODE:
            if (player_state_cycle_led_mode(true)) {
                ESP_DIAG_EVENT("BUTTON", "Nut GPIO%d: Doi che do LED", (int)pin);
            } else {
                ESP_LOGI(TAG, "[GPIO%d] Bo qua doi che do LED (den dang TAT)", (int)pin);
            }
            break;
        default:
            break;
    }
}

static void handle_btn_hold_tick(int btn_idx)
{
    if (btn_idx == BTN_IDX_NEXT) {
        player_state_adjust_volume(+5, true);
    } else if (btn_idx == BTN_IDX_PREV) {
        player_state_adjust_volume(-5, true);
    } else if (btn_idx == BTN_IDX_LED_MODE) {
        player_status_t st;
        player_state_get_status(&st);
        if (!st.led_power) {
            return;
        }
        int next_b = (int)st.led_brightness + (s_dim_direction * 4);
        if (next_b <= 5) {
            next_b = 5;
            s_dim_direction = 1;
        } else if (next_b >= 100) {
            next_b = 100;
            s_dim_direction = -1;
        }
        player_state_set_led_brightness(next_b, true);
    }
}

static void handle_boot_clicks(uint8_t clicks)
{
    if (clicks == 1) {
        ESP_LOGI(TAG, "[BOOT GPIO9] 1-Click -> Cycle LED Mode");
        player_state_cycle_led_mode(true);
    } else if (clicks == 2) {
        ESP_LOGI(TAG, "[BOOT GPIO9] 2-Click -> Play / Pause");
        player_state_toggle_play(true);
    } else if (clicks == 3) {
        ESP_LOGI(TAG, "[BOOT GPIO9] 3-Click -> Next Track");
        player_state_next_track(true);
    } else if (clicks >= 4) {
        ESP_LOGE(TAG, "[BOOT GPIO9] 4-Click -> ESP Insights Core Dump Demo!");
        esp_insights_send_data();
        led_controller_flash_alert(255, 0, 0, 2);
        vTaskDelay(pdMS_TO_TICKS(600));
        volatile int *null_ptr = (volatile int *)0x00000000;
        *null_ptr = 0xDEADBEEF;
    }
}

static void perform_full_factory_reset(const char *trigger)
{
    ESP_LOGW(TAG, "[%s] Giu >= 5s -> Full Factory Reset (xoa nvs + fctry)!", trigger);
    led_controller_flash_alert(255, 0, 0, 3);
    vTaskDelay(pdMS_TO_TICKS(950));

    nvs_flash_deinit_partition("fctry");
    esp_err_t err_fctry = nvs_flash_erase_partition("fctry");
    nvs_flash_deinit();
    esp_err_t err_nvs = nvs_flash_erase();

    ESP_LOGW(TAG, "Full Factory Reset xong (fctry=%s, nvs=%s) -> Khoi dong lai...",
             esp_err_to_name(err_fctry), esp_err_to_name(err_nvs));
    vTaskDelay(pdMS_TO_TICKS(150));
    esp_restart();
}

static void input_poll_task(void *arg)
{
    (void)arg;
    uint16_t hold_ticks[4] = {0};
    bool long_triggered[4] = {false};

    bool boot_was_pressed = false;
    int64_t boot_press_start_us = 0;
    int64_t boot_last_release_us = 0;
    uint8_t boot_click_count = 0;
    bool boot_reset_triggered = false;

    bool wifi_combo_active = false;
    int64_t wifi_combo_start_us = 0;
    bool wifi_combo_triggered = false;

    while (1) {
        bool any_active = false;
        int64_t now_us = esp_timer_get_time();

        bool boot_pressed = (gpio_get_level(BEATBOX_BOOT_BTN_GPIO) == BEATBOX_BOOT_ACTIVE_LEVEL);
        if (boot_pressed || boot_click_count > 0) {
            any_active = true;
        }
        if (boot_pressed && !boot_was_pressed) {
            boot_press_start_us = now_us;
            boot_reset_triggered = false;
        } else if (boot_pressed && !boot_reset_triggered &&
                   (now_us - boot_press_start_us) >= 5000000LL) {
            boot_reset_triggered = true;
            boot_click_count = 0;
            perform_full_factory_reset("BOOT GPIO9");
        } else if (!boot_pressed && boot_was_pressed) {
            int64_t held_us = now_us - boot_press_start_us;
            if (!boot_reset_triggered && held_us >= 30000LL && held_us < 1000000LL) {
                boot_click_count++;
                boot_last_release_us = now_us;
            }
        }
        boot_was_pressed = boot_pressed;

        if (!boot_pressed && boot_click_count > 0 &&
            (now_us - boot_last_release_us) >= 350000LL) {
            uint8_t clicks = boot_click_count;
            boot_click_count = 0;
            handle_boot_clicks(clicks);
        }

        bool btn_pressed[4] = {false};
        for (int i = 0; i < 4; i++) {
            int level = gpio_get_level(s_btn_gpios[i]);
            if (s_ignore_until_high[i]) {
                if (level != 0) {
                    s_ignore_until_high[i] = false;
                }
                hold_ticks[i] = 0;
                long_triggered[i] = false;
                continue;
            }
            btn_pressed[i] = (level == 0); /* Active LOW */
        }

        bool combo_both = btn_pressed[BTN_IDX_NEXT] && btn_pressed[BTN_IDX_PREV];
        if (combo_both) {
            any_active = true;
            if (!wifi_combo_active) {
                wifi_combo_active = true;
                wifi_combo_start_us = now_us;
                wifi_combo_triggered = false;
            }
            long_triggered[BTN_IDX_NEXT] = true;
            long_triggered[BTN_IDX_PREV] = true;
            if (!wifi_combo_triggered && (now_us - wifi_combo_start_us) >= 5000000LL) {
                wifi_combo_triggered = true;
                perform_full_factory_reset("COMBO GPIO18+19");
            }
        } else if (wifi_combo_active) {
            if (!btn_pressed[BTN_IDX_NEXT] && !btn_pressed[BTN_IDX_PREV]) {
                wifi_combo_active = false;
                wifi_combo_triggered = false;
                hold_ticks[BTN_IDX_NEXT] = 0;
                hold_ticks[BTN_IDX_PREV] = 0;
                long_triggered[BTN_IDX_NEXT] = false;
                long_triggered[BTN_IDX_PREV] = false;
            } else {
                any_active = true;
                long_triggered[BTN_IDX_NEXT] = true;
                long_triggered[BTN_IDX_PREV] = true;
            }
        }

        for (int i = 0; i < 4; i++) {
            if (s_ignore_until_high[i]) {
                continue;
            }
            if (wifi_combo_active && (i == BTN_IDX_NEXT || i == BTN_IDX_PREV)) {
                continue;
            }

            bool pressed = btn_pressed[i];
            if (pressed || hold_ticks[i] > 0) {
                any_active = true;
            }
            if (pressed) {
                hold_ticks[i]++;
                if (hold_ticks[i] == LONG_PRESS_TICKS) {
                    long_triggered[i] = true;
                    if (i == BTN_IDX_PLAY_PAUSE) {
                        ESP_DIAG_EVENT("BUTTON", "Nut GPIO10 [Giu]: Bat/Tat LED");
                        player_state_toggle_led_power(true);
                    } else {
                        handle_btn_hold_tick(i);
                    }
                } else if (i != BTN_IDX_PLAY_PAUSE &&
                           hold_ticks[i] > LONG_PRESS_TICKS &&
                           ((hold_ticks[i] - LONG_PRESS_TICKS) % REPEAT_HOLD_TICKS == 0)) {
                    handle_btn_hold_tick(i);
                }
            } else {
                if (hold_ticks[i] >= DEBOUNCE_TICKS && !long_triggered[i]) {
                    handle_btn_short_press(i);
                }
                if (long_triggered[i] && i == BTN_IDX_LED_MODE) {
                    s_dim_direction = -s_dim_direction;
                }
                hold_ticks[i] = 0;
                long_triggered[i] = false;
            }
        }

        uint32_t poll_ms = (any_active || app_pm_is_locked()) ? POLL_INTERVAL_MS : 80;
        vTaskDelay(pdMS_TO_TICKS(poll_ms));
    }
}

esp_err_t btn_input_init(void)
{
    init_direct_buttons();

    xTaskCreate(input_poll_task, "input_task", 4096, NULL, 4, NULL);

    ESP_LOGI(TAG, "Buttons ready (GPIO10=Play, GPIO18=Next, GPIO19=Prev, GPIO2=LED, Hold GPIO18+19 5s=FactoryReset(nvs+fctry))");
    return ESP_OK;
}

bool btn_input_is_ready(void)
{
    return s_ready;
}
