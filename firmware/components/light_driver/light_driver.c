/*
 * ESP32-C3 WS2812 LED Strip Driver
 */

#include <stdio.h>
#include <string.h>
#include <math.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "freertos/task.h"

#include "light_driver.h"
#include "app_storage.h"

#define TAG "light_driver"

#define LIGHT_PARAM_CHECK(con) do {         if (!(con)) {             ESP_LOGE(TAG, "<ESP_ERR_INVALID_ARG> !(%s)", #con);             return ESP_ERR_INVALID_ARG;         }     } while(0)

#define LIGHT_ERROR_CHECK(con, err, format, ...) do {         if (con) {             if(*format != '\0')                 ESP_LOGW(TAG, "<%s> " format, esp_err_to_name(err), ##__VA_ARGS__);             return err;         }     } while(0)

#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif
#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif

typedef struct {
    uint8_t mode;
    uint8_t on;
    uint16_t hue;
    uint8_t saturation;
    uint8_t value;
    uint8_t color_temperature;
    uint8_t brightness;
    uint32_t fade_period_ms;
    uint32_t blink_period_ms;
} light_status_t;

#define LIGHT_STATUS_STORE_KEY   "light_status"
#define LIGHT_FADE_PERIOD_MAX_MS (3 * 1000)

static light_status_t g_light_status   = {0};
static bool g_light_blink_flag         = false;
static TimerHandle_t g_fade_timer      = NULL;
static TimerHandle_t g_blink_timer     = NULL;
static int g_fade_mode                 = MODE_NONE;
static uint16_t g_fade_hue             = 0;

/* LED Strip handle */
static led_strip_handle_t g_strip      = NULL;
static uint32_t g_max_leds             = 0;

/* Current RGB values */
static uint8_t g_cur_red   = 0;
static uint8_t g_cur_green = 0;
static uint8_t g_cur_blue  = 0;

/* Blink / Breath / Rainbow state */
static uint8_t g_blink_red   = 0;
static uint8_t g_blink_green = 0;
static uint8_t g_blink_blue  = 0;
static bool    g_blink_on    = false;
static bool    g_breath_mode = false;
static bool    g_rainbow_mode = false;
static uint16_t g_rainbow_hue = 0;
static uint8_t g_breath_step = 0;

/* Set all LEDs in the strip to the same color and refresh */
static esp_err_t strip_set_all(uint8_t red, uint8_t green, uint8_t blue)
{
    if (!g_strip) {
        return ESP_ERR_INVALID_STATE;
    }

    for (uint32_t i = 0; i < g_max_leds; i++) {
        esp_err_t ret = led_strip_set_pixel(g_strip, i, red, green, blue);
        if (ret != ESP_OK) {
            return ret;
        }
    }

    g_cur_red   = red;
    g_cur_green = green;
    g_cur_blue  = blue;

    return led_strip_refresh(g_strip);
}

/* Clear all LEDs (turn off) */
static esp_err_t strip_clear(void)
{
    if (!g_strip) {
        return ESP_ERR_INVALID_STATE;
    }

    g_cur_red   = 0;
    g_cur_green = 0;
    g_cur_blue  = 0;

    return led_strip_clear(g_strip);
}

/* ========================== Init / Deinit ========================== */

esp_err_t light_driver_init(light_driver_config_t *config)
{
    esp_err_t ret = app_storage_get(LIGHT_STATUS_STORE_KEY, &g_light_status, sizeof(light_status_t));

    if (ret != ESP_OK) {
        g_light_status.mode              = MODE_HSV;
        g_light_status.on                = 0;
        g_light_status.hue               = 0;
        g_light_status.saturation        = 100;
        g_light_status.value             = 100;
        g_light_status.color_temperature = 0;
        g_light_status.brightness        = 30;
        g_light_status.fade_period_ms    = config->fade_period_ms;
        g_light_status.blink_period_ms   = config->blink_period_ms;
    }

    g_max_leds = config->max_leds;

    /* Configure the LED strip */
    led_strip_config_t strip_config = {
        .strip_gpio_num = config->gpio_strip,
        .max_leds = config->max_leds,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };

    /* Configure the RMT backend */
    led_strip_rmt_config_t rmt_config = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = 10 * 1000 * 1000, // 10MHz
        .flags.with_dma = false,
    };

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_config, &rmt_config, &g_strip));

    ESP_LOGD(TAG, "hue: %d, saturation: %d, value: %d",
             g_light_status.hue, g_light_status.saturation, g_light_status.value);

    return ESP_OK;
}

esp_err_t light_driver_deinit()
{
    if (g_strip) {
        led_strip_del(g_strip);
        g_strip = NULL;
    }
    return ESP_OK;
}

esp_err_t light_driver_config(uint32_t fade_period_ms, uint32_t blink_period_ms)
{
    g_light_status.fade_period_ms  = fade_period_ms;
    g_light_status.blink_period_ms = blink_period_ms;
    return ESP_OK;
}

/* ========================== HSV <-> RGB ========================== */

static esp_err_t light_driver_hsv2rgb(uint16_t hue, uint8_t saturation, uint8_t value,
                                      uint8_t *red, uint8_t *green, uint8_t *blue)
{
    hue = hue % 360;
    uint16_t hi = (hue / 60) % 6;
    uint16_t F = 100 * hue / 60 - 100 * hi;
    uint16_t P = value * (100 - saturation) / 100;
    uint16_t Q = value * (10000 - F * saturation) / 10000;
    uint16_t T = value * (10000 - saturation * (100 - F)) / 10000;

    switch (hi) {
        case 0:
            *red   = value;
            *green = T;
            *blue  = P;
            break;

        case 1:
            *red   = Q;
            *green = value;
            *blue  = P;
            break;

        case 2:
            *red   = P;
            *green = value;
            *blue  = T;
            break;

        case 3:
            *red   = P;
            *green = Q;
            *blue  = value;
            break;

        case 4:
            *red   = T;
            *green = P;
            *blue  = value;
            break;

        case 5:
            *red   = value;
            *green = P;
            *blue  = Q;
            break;

        default:
            return ESP_FAIL;
    }

    *red   = *red * 255 / 100;
    *green = *green * 255 / 100;
    *blue  = *blue * 255 / 100;

    return ESP_OK;
}

static void light_driver_rgb2hsv(uint16_t red, uint16_t green, uint16_t blue,
                                 uint16_t *h, uint8_t *s, uint8_t *v)
{
    double r = (double)red / 255.0;
    double g = (double)green / 255.0;
    double b = (double)blue / 255.0;

    double cmax = fmax(r, fmax(g, b));
    double cmin = fmin(r, fmin(g, b));
    double diff = cmax - cmin;

    double hue = 0;
    double sat = 0;
    double value = cmax;

    if (diff != 0) {
        if (cmax == r) {
            hue = fmod((60 * ((g - b) / diff) + 360), 360);
        } else if (cmax == g) {
            hue = fmod((60 * ((b - r) / diff) + 120), 360);
        } else if (cmax == b) {
            hue = fmod((60 * ((r - g) / diff) + 240), 360);
        }
    }

    if (cmax != 0) {
        sat = (diff / cmax) * 100;
    }

    *h = (uint16_t)hue;
    *s = (uint8_t)(sat + 0.5);
    *v = (uint8_t)(value * 100 + 0.5);
}

/* ========================== Set Functions ========================== */

esp_err_t light_driver_set_rgb(uint8_t red, uint8_t green, uint8_t blue)
{
    return strip_set_all(red, green, blue);
}

esp_err_t light_driver_set_pixel_rgb(uint32_t index, uint8_t red, uint8_t green, uint8_t blue)
{
    if (!g_strip || index >= g_max_leds) {
        return ESP_ERR_INVALID_ARG;
    }
    esp_err_t ret = led_strip_set_pixel(g_strip, index, red, green, blue);
    if (ret != ESP_OK) return ret;
    return led_strip_refresh(g_strip);
}

esp_err_t light_driver_set_pixels_rgb(const uint8_t rgb[][3], uint32_t num_leds)
{
    if (!g_strip || !rgb) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t count = MIN(num_leds, g_max_leds);
    for (uint32_t i = 0; i < count; i++) {
        esp_err_t ret = led_strip_set_pixel(g_strip, i, rgb[i][0], rgb[i][1], rgb[i][2]);
        if (ret != ESP_OK) {
            return ret;
        }
    }
    for (uint32_t i = count; i < g_max_leds; i++) {
        led_strip_set_pixel(g_strip, i, 0, 0, 0);
    }
    return led_strip_refresh(g_strip);
}

esp_err_t light_driver_set_pixel_hsv(uint32_t index, uint16_t hue, uint8_t saturation, uint8_t value)
{
    if (!g_strip || index >= g_max_leds) {
        return ESP_ERR_INVALID_ARG;
    }
    uint8_t red = 0, green = 0, blue = 0;
    esp_err_t ret = light_driver_hsv2rgb(hue, saturation, value, &red, &green, &blue);
    if (ret != ESP_OK) return ret;
    ret = led_strip_set_pixel(g_strip, index, red, green, blue);
    if (ret != ESP_OK) return ret;
    return led_strip_refresh(g_strip);
}

esp_err_t light_driver_set_multi_color(const uint16_t hues[], uint32_t num_leds)
{
    if (!g_strip || !hues) {
        return ESP_ERR_INVALID_ARG;
    }
    uint32_t count = MIN(num_leds, g_max_leds);
    for (uint32_t i = 0; i < count; i++) {
        uint8_t red = 0, green = 0, blue = 0;
        light_driver_hsv2rgb(hues[i], 100, 100, &red, &green, &blue);
        led_strip_set_pixel(g_strip, i, red, green, blue);
    }
    g_light_status.on = 1;
    return led_strip_refresh(g_strip);
}

esp_err_t light_driver_set_hsv(uint16_t hue, uint8_t saturation, uint8_t value)
{
    LIGHT_PARAM_CHECK(hue <= 360);
    LIGHT_PARAM_CHECK(saturation <= 100);
    LIGHT_PARAM_CHECK(value <= 100);

    esp_err_t ret = ESP_OK;
    uint8_t red   = 0;
    uint8_t green = 0;
    uint8_t blue  = 0;

    ret = light_driver_hsv2rgb(hue, saturation, value, &red, &green, &blue);
    LIGHT_ERROR_CHECK(ret < 0, ret, "light_driver_hsv2rgb, ret: %d", ret);

    ret = strip_set_all(red, green, blue);
    LIGHT_ERROR_CHECK(ret != ESP_OK, ret, "strip_set_all failed");

    g_light_status.mode       = MODE_HSV;
    g_light_status.on         = 1;
    g_light_status.hue        = hue;
    g_light_status.value      = value;
    g_light_status.saturation = saturation;

    ret = app_storage_set(LIGHT_STATUS_STORE_KEY, &g_light_status, sizeof(light_status_t));
    LIGHT_ERROR_CHECK(ret < 0, ret, "app_storage_set, ret: %d", ret);

    return ESP_OK;
}

esp_err_t light_driver_set_hue(uint16_t hue)
{
    return light_driver_set_hsv(hue, g_light_status.saturation, g_light_status.value);
}

esp_err_t light_driver_set_saturation(uint8_t saturation)
{
    return light_driver_set_hsv(g_light_status.hue, saturation, g_light_status.value);
}

esp_err_t light_driver_set_value(uint8_t value)
{
    return light_driver_set_hsv(g_light_status.hue, g_light_status.saturation, value);
}

esp_err_t light_driver_set_brightness(uint8_t brightness)
{
    return light_driver_set_value(brightness);
}

esp_err_t light_driver_set_ctb(uint8_t color_temperature, uint8_t brightness)
{
    LIGHT_PARAM_CHECK(brightness <= 100);
    LIGHT_PARAM_CHECK(color_temperature <= 100);

    /* Warm tone: (255, 180, 80), Cold tone: (200, 220, 255) */
    uint8_t warm_r = 255, warm_g = 180, warm_b = 80;
    uint8_t cold_r = 200, cold_g = 220, cold_b = 255;

    uint8_t r = (warm_r * color_temperature + cold_r * (100 - color_temperature)) / 100;
    uint8_t g = (warm_g * color_temperature + cold_g * (100 - color_temperature)) / 100;
    uint8_t b = (warm_b * color_temperature + cold_b * (100 - color_temperature)) / 100;

    r = r * brightness / 100;
    g = g * brightness / 100;
    b = b * brightness / 100;

    esp_err_t ret = strip_set_all(r, g, b);
    LIGHT_ERROR_CHECK(ret != ESP_OK, ret, "strip_set_all failed");

    g_light_status.mode              = MODE_CTB;
    g_light_status.on                = 1;
    g_light_status.color_temperature = color_temperature;
    g_light_status.brightness        = brightness;

    ret = app_storage_set(LIGHT_STATUS_STORE_KEY, &g_light_status, sizeof(light_status_t));
    LIGHT_ERROR_CHECK(ret < 0, ret, "app_storage_set, ret: %d", ret);

    return ESP_OK;
}

uint16_t light_driver_get_hue() { return g_light_status.hue; }
uint8_t light_driver_get_saturation() { return g_light_status.saturation; }
uint8_t light_driver_get_value() { return g_light_status.value; }
uint8_t light_driver_get_color_temperature() { return g_light_status.color_temperature; }
uint8_t light_driver_get_brightness() { return g_light_status.brightness; }
uint8_t light_driver_get_mode() { return g_light_status.mode; }
bool light_driver_get_switch() { return g_light_status.on; }

/* ========================== Switch ========================== */

esp_err_t light_driver_set_switch(bool on)
{
    esp_err_t ret     = ESP_OK;
    g_light_status.on = on;

    if (!g_light_status.on) {
        light_driver_rainbow_stop();
        light_driver_blink_stop();
        ret = strip_clear();
        LIGHT_ERROR_CHECK(ret != ESP_OK, ESP_FAIL, "strip_clear failed");
    } else {
        switch (g_light_status.mode) {
            case MODE_HSV:
                g_light_status.value = (g_light_status.value) ? g_light_status.value : 100;
                ret = light_driver_set_hsv(g_light_status.hue, g_light_status.saturation, g_light_status.value);
                LIGHT_ERROR_CHECK(ret < 0, ESP_FAIL, "light_driver_set_hsv, ret: %d", ret);
                break;

            case MODE_CTB:
                g_light_status.brightness = (g_light_status.brightness) ? g_light_status.brightness : 100;
                ret = light_driver_set_ctb(g_light_status.color_temperature, g_light_status.brightness);
                LIGHT_ERROR_CHECK(ret < 0, ESP_FAIL, "light_driver_set_ctb, ret: %d", ret);
                break;

            default:
                break;
        }
    }

    ret = app_storage_set(LIGHT_STATUS_STORE_KEY, &g_light_status, sizeof(light_status_t));
    LIGHT_ERROR_CHECK(ret < 0, ret, "app_storage_set, ret: %d", ret);

    return ESP_OK;
}

/* ========================== Blink / Breath / Rainbow ========================== */

static void blink_timer_cb(TimerHandle_t timer)
{
    if (g_rainbow_mode) {
        for (uint32_t i = 0; i < g_max_leds; i++) {
            uint16_t hue = (g_rainbow_hue + (i * 360 / (g_max_leds > 1 ? g_max_leds : 1))) % 360;
            uint8_t r = 0, g = 0, b = 0;
            light_driver_hsv2rgb(hue, 100, 100, &r, &g, &b);
            led_strip_set_pixel(g_strip, i, r, g, b);
        }
        led_strip_refresh(g_strip);
        g_rainbow_hue = (g_rainbow_hue + 4) % 360;
    } else if (g_breath_mode) {
        static const uint8_t breath_table[] = {
            0, 10, 30, 60, 100, 140, 180, 210, 235, 250,
            255, 250, 235, 210, 180, 140, 100, 60, 30, 10
        };
        uint8_t scale = breath_table[g_breath_step % 20];

        uint8_t r = (uint16_t)g_blink_red   * scale / 255;
        uint8_t g = (uint16_t)g_blink_green * scale / 255;
        uint8_t b = (uint16_t)g_blink_blue  * scale / 255;

        strip_set_all(r, g, b);
        g_breath_step++;
    } else {
        g_blink_on = !g_blink_on;
        if (g_blink_on) {
            strip_set_all(g_blink_red, g_blink_green, g_blink_blue);
        } else {
            strip_clear();
        }
    }
}

esp_err_t light_driver_breath_start(uint8_t red, uint8_t green, uint8_t blue)
{
    light_driver_blink_stop();

    g_blink_red   = red;
    g_blink_green = green;
    g_blink_blue  = blue;
    g_breath_mode = true;
    g_breath_step = 0;
    g_light_blink_flag = true;

    uint32_t step_ms = g_light_status.blink_period_ms / 20;
    if (step_ms < 20) step_ms = 20;

    g_blink_timer = xTimerCreate("breath_timer", pdMS_TO_TICKS(step_ms),
                                 pdTRUE, NULL, blink_timer_cb);
    if (g_blink_timer) {
        xTimerStart(g_blink_timer, 0);
    }

    return ESP_OK;
}

esp_err_t light_driver_breath_stop()
{
    if (g_light_blink_flag == false) {
        return ESP_OK;
    }

    light_driver_blink_stop();
    if (g_light_status.on) {
        light_driver_set_switch(true);
    }

    return ESP_OK;
}

esp_err_t light_driver_blink_start(uint8_t red, uint8_t green, uint8_t blue)
{
    light_driver_blink_stop();

    g_blink_red   = red;
    g_blink_green = green;
    g_blink_blue  = blue;
    g_blink_on    = false;
    g_breath_mode = false;
    g_light_blink_flag = true;

    uint32_t period_ms = g_light_status.blink_period_ms / 2;
    if (period_ms < 50) period_ms = 50;

    g_blink_timer = xTimerCreate("blink_timer", pdMS_TO_TICKS(period_ms),
                                 pdTRUE, NULL, blink_timer_cb);
    if (g_blink_timer) {
        xTimerStart(g_blink_timer, 0);
    }

    return ESP_OK;
}

esp_err_t light_driver_blink_stop()
{
    if (g_blink_timer) {
        xTimerStop(g_blink_timer, portMAX_DELAY);
        xTimerDelete(g_blink_timer, portMAX_DELAY);
        g_blink_timer = NULL;
    }

    g_light_blink_flag = false;
    g_breath_mode = false;
    g_rainbow_mode = false;

    return ESP_OK;
}

esp_err_t light_driver_rainbow_start(void)
{
    light_driver_blink_stop();
    g_rainbow_mode = true;
    g_rainbow_hue = 0;
    g_light_blink_flag = true;

    g_blink_timer = xTimerCreate("rainbow_timer", pdMS_TO_TICKS(30),
                                 pdTRUE, NULL, blink_timer_cb);
    if (g_blink_timer) {
        xTimerStart(g_blink_timer, 0);
    }
    return ESP_OK;
}

esp_err_t light_driver_rainbow_stop(void)
{
    if (!g_rainbow_mode) {
        return ESP_OK;
    }
    g_rainbow_mode = false;
    light_driver_blink_stop();
    return ESP_OK;
}

/* ========================== Fade compatibility ========================== */

esp_err_t light_driver_fade_brightness(uint8_t brightness)
{
    return light_driver_set_value(brightness);
}

esp_err_t light_driver_fade_hue(uint16_t hue)
{
    return light_driver_set_hue(hue);
}

esp_err_t light_driver_fade_warm(uint8_t color_temperature)
{
    return light_driver_set_ctb(color_temperature, g_light_status.brightness);
}

esp_err_t light_driver_fade_stop()
{
    return ESP_OK;
}
