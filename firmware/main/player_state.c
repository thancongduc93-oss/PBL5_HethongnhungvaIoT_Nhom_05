#include "player_state.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "app_storage.h"
#include "app_pm.h"

static const char *TAG = "player_state";

#define PREFS_STORAGE_KEY "beatbox_prefs"

typedef struct {
    int volume;
    uint8_t led_mode;
    uint16_t led_hue;
    uint8_t led_saturation;
    uint8_t led_brightness;
    bool led_power;
    bool beat_use_custom_color;
} beatbox_prefs_t;

typedef struct {
    bool is_playing;
    int current_track;
    uint32_t track_generation;
    int track_count;
    char track_names[BEATBOX_MAX_TRACKS][BEATBOX_TRACK_NAME_MAX];
    bool sd_mounted;
    char sd_status[48];
    int volume;
    bool led_power;
    beatbox_led_mode_t led_mode;
    uint16_t led_hue;
    uint8_t led_saturation;
    uint8_t led_brightness;
    bool beat_use_custom_color;
} player_state_internal_t;

static player_state_internal_t s_state = {
    .is_playing = false,
    .current_track = 0,
    .track_generation = 0,
    .track_count = 0,
    .sd_mounted = false,
    .sd_status = "Chua kiem tra SD",
    .volume = 70,
    .led_power = true,
    .led_mode = LED_MODE_BEAT_SYNC,
    .led_hue = 0,
    .led_saturation = 100,
    .led_brightness = 80,
    .beat_use_custom_color = false,
};

static SemaphoreHandle_t s_mutex = NULL;
static player_state_sync_cb_t s_sync_cb = NULL;
static volatile bool s_prefs_dirty = false;

static void update_pm_lock_locked(void)
{
    bool active = s_state.is_playing || s_state.led_power;
    if (active) {
        app_pm_lock_acquire();
    } else {
        app_pm_lock_release();
    }
}

static void trigger_sync(bool notify_sync)
{
    if (notify_sync && s_sync_cb) {
        s_sync_cb();
    }
}

void player_state_init(void)
{
    if (!s_mutex) {
        s_mutex = xSemaphoreCreateMutex();
    }

    beatbox_prefs_t prefs = {0};
    if (app_storage_get(PREFS_STORAGE_KEY, &prefs, sizeof(prefs)) == ESP_OK) {
        xSemaphoreTake(s_mutex, portMAX_DELAY);
        if (prefs.volume >= 0 && prefs.volume <= 100) {
            s_state.volume = prefs.volume;
        }
        if (prefs.led_mode < LED_MODE_COUNT) {
            s_state.led_mode = (beatbox_led_mode_t)prefs.led_mode;
        }
        if (prefs.led_hue <= 360) {
            s_state.led_hue = prefs.led_hue;
        }
        if (prefs.led_saturation <= 100) {
            s_state.led_saturation = prefs.led_saturation;
        }
        if (prefs.led_brightness >= 5 && prefs.led_brightness <= 100) {
            s_state.led_brightness = prefs.led_brightness;
        }
        s_state.led_power = prefs.led_power;
        s_state.beat_use_custom_color = false;
        update_pm_lock_locked();
        xSemaphoreGive(s_mutex);
        ESP_LOGI(TAG, "Loaded saved preferences: vol=%d, mode=%s, bright=%d%%",
                 s_state.volume, player_state_mode_to_str(s_state.led_mode), s_state.led_brightness);
    }
}

void player_state_register_sync_cb(player_state_sync_cb_t cb)
{
    s_sync_cb = cb;
}

void player_state_get_status(player_status_t *out)
{
    if (!out || !s_mutex) {
        return;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    out->is_playing = s_state.is_playing;
    out->current_track = s_state.current_track;
    out->track_generation = s_state.track_generation;
    out->track_count = s_state.track_count;
    if (s_state.track_count > 0 && s_state.current_track >= 0 && s_state.current_track < s_state.track_count) {
        snprintf(out->current_track_name, sizeof(out->current_track_name), "%s",
                 s_state.track_names[s_state.current_track]);
    } else {
        out->current_track_name[0] = '\0';
    }
    out->sd_mounted = s_state.sd_mounted;
    snprintf(out->sd_status, sizeof(out->sd_status), "%s", s_state.sd_status);
    out->volume = s_state.volume;
    out->led_power = s_state.led_power;
    out->led_mode = s_state.led_mode;
    out->led_hue = s_state.led_hue;
    out->led_saturation = s_state.led_saturation;
    out->led_brightness = s_state.led_brightness;
    out->beat_use_custom_color = s_state.beat_use_custom_color;
    xSemaphoreGive(s_mutex);
}

bool player_state_get_track_name(int index, char *out_buf, size_t buf_len)
{
    if (!out_buf || buf_len == 0 || !s_mutex) {
        return false;
    }
    bool ok = false;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (index >= 0 && index < s_state.track_count) {
        snprintf(out_buf, buf_len, "%s", s_state.track_names[index]);
        ok = true;
    } else {
        out_buf[0] = '\0';
    }
    xSemaphoreGive(s_mutex);
    return ok;
}

void player_state_set_playing(bool playing, bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_state.sd_mounted || s_state.track_count == 0) {
        s_state.is_playing = false;
    } else {
        s_state.is_playing = playing;
    }
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_toggle_play(bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_state.sd_mounted || s_state.track_count == 0) {
        s_state.is_playing = false;
    } else {
        s_state.is_playing = !s_state.is_playing;
    }
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_next_track(bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_state.track_count > 0) {
        s_state.current_track = (s_state.current_track + 1) % s_state.track_count;
    }
    s_state.track_generation++;
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_prev_track(bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_state.track_count > 0) {
        s_state.current_track = (s_state.current_track - 1 + s_state.track_count) % s_state.track_count;
    }
    s_state.track_generation++;
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_select_track(int index, bool auto_play, bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (s_state.track_count > 0 && index >= 0 && index < s_state.track_count) {
        s_state.current_track = index;
        s_state.track_generation++;
        if (auto_play && s_state.sd_mounted) {
            s_state.is_playing = true;
        }
    }
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

bool player_state_select_track_by_name(const char *name, bool auto_play, bool notify_sync)
{
    if (!name) {
        return false;
    }
    bool found = false;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    for (int i = 0; i < s_state.track_count; i++) {
        if (strcmp(s_state.track_names[i], name) == 0) {
            s_state.current_track = i;
            s_state.track_generation++;
            if (auto_play && s_state.sd_mounted) {
                s_state.is_playing = true;
            }
            found = true;
            break;
        }
    }
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    if (found) {
        trigger_sync(notify_sync);
    }
    return found;
}

void player_state_set_volume(int volume, bool notify_sync)
{
    if (volume < 0) volume = 0;
    if (volume > 100) volume = 100;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_state.volume = volume;
    s_prefs_dirty = true;
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_adjust_volume(int delta, bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    int v = s_state.volume + delta;
    if (v < 0) v = 0;
    if (v > 100) v = 100;
    s_state.volume = v;
    s_prefs_dirty = true;
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_set_led_power(bool power, bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_state.led_power = power;
    s_prefs_dirty = true;
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_toggle_led_power(bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_state.led_power = !s_state.led_power;
    s_prefs_dirty = true;
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

bool player_state_set_led_mode(beatbox_led_mode_t mode, bool notify_sync)
{
    if (mode >= LED_MODE_COUNT) {
        return false;
    }
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_state.led_power) {
        xSemaphoreGive(s_mutex);
        return false;
    }
    s_state.led_mode = mode;
    s_state.beat_use_custom_color = false;
    s_prefs_dirty = true;
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
    return true;
}

bool player_state_cycle_led_mode(bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_state.led_power) {
        xSemaphoreGive(s_mutex);
        return false;
    }
    s_state.led_mode = (beatbox_led_mode_t)((s_state.led_mode + 1) % LED_MODE_COUNT);
    s_state.beat_use_custom_color = false;
    s_prefs_dirty = true;
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
    return true;
}

bool player_state_set_led_hsv(int hue, int saturation, bool from_app, bool notify_sync)
{
    (void)from_app;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_state.led_power || s_state.led_mode != LED_MODE_CHILL) {
        xSemaphoreGive(s_mutex);
        return false;
    }
    if (hue >= 0) {
        if (hue > 360) hue = 360;
        s_state.led_hue = (uint16_t)hue;
    }
    if (saturation >= 0) {
        if (saturation > 100) saturation = 100;
        s_state.led_saturation = (uint8_t)saturation;
    }
    s_prefs_dirty = true;
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
    return true;
}

bool player_state_set_led_brightness(int brightness, bool notify_sync)
{
    if (brightness < 5) brightness = 5;
    if (brightness > 100) brightness = 100;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_state.led_power) {
        xSemaphoreGive(s_mutex);
        return false;
    }
    s_state.led_brightness = (uint8_t)brightness;
    s_prefs_dirty = true;
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
    return true;
}

void player_state_set_sd_tracks(bool mounted, const char *status,
                                char names[][BEATBOX_TRACK_NAME_MAX], int count,
                                bool notify_sync)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    s_state.sd_mounted = mounted;
    snprintf(s_state.sd_status, sizeof(s_state.sd_status), "%s", status ? status : "Unknown");

    if (!mounted || count <= 0 || !names) {
        s_state.track_count = 0;
        s_state.current_track = 0;
        s_state.is_playing = false;
    } else {
        int clamped = (count > BEATBOX_MAX_TRACKS) ? BEATBOX_MAX_TRACKS : count;
        s_state.track_count = clamped;
        for (int i = 0; i < clamped; i++) {
            snprintf(s_state.track_names[i], BEATBOX_TRACK_NAME_MAX, "%s", names[i]);
        }
        if (s_state.current_track >= clamped) {
            s_state.current_track = 0;
        }
    }
    s_state.track_generation++;
    update_pm_lock_locked();
    xSemaphoreGive(s_mutex);
    trigger_sync(notify_sync);
}

void player_state_save_prefs(void)
{
    if (!s_prefs_dirty || !s_mutex) {
        return;
    }
    beatbox_prefs_t prefs = {0};
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    prefs.volume = s_state.volume;
    prefs.led_mode = (uint8_t)s_state.led_mode;
    prefs.led_hue = s_state.led_hue;
    prefs.led_saturation = s_state.led_saturation;
    prefs.led_brightness = s_state.led_brightness;
    prefs.led_power = s_state.led_power;
    prefs.beat_use_custom_color = s_state.beat_use_custom_color;
    s_prefs_dirty = false;
    xSemaphoreGive(s_mutex);

    app_storage_set(PREFS_STORAGE_KEY, &prefs, sizeof(prefs));
}

const char *player_state_mode_to_str(beatbox_led_mode_t mode)
{
    switch (mode) {
        case LED_MODE_BEAT_SYNC: return "Beat Sync";
        case LED_MODE_RAINBOW:   return "Rainbow";
        case LED_MODE_CHILL:     return "Chill";
        default:                 return "Beat Sync";
    }
}

beatbox_led_mode_t player_state_str_to_mode(const char *str)
{
    if (!str) return LED_MODE_BEAT_SYNC;
    if (strcasecmp(str, "Beat Sync") == 0) return LED_MODE_BEAT_SYNC;
    if (strcasecmp(str, "Rainbow") == 0)   return LED_MODE_RAINBOW;
    if (strcasecmp(str, "Chill") == 0)     return LED_MODE_CHILL;
    return LED_MODE_BEAT_SYNC;
}
