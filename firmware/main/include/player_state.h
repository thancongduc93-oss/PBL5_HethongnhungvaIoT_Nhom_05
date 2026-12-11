#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BEATBOX_MAX_TRACKS          32
#define BEATBOX_TRACK_NAME_MAX      64
#define BEATBOX_RMAKER_MAX_TRACKS   12

typedef enum {
    LED_MODE_BEAT_SYNC = 0,
    LED_MODE_RAINBOW   = 1,
    LED_MODE_CHILL     = 2,
    LED_MODE_COUNT
} beatbox_led_mode_t;

/* Lightweight status struct (~144 bytes) safe for stack allocation in any task */
typedef struct {
    bool is_playing;
    int current_track;
    uint32_t track_generation;
    int track_count;
    char current_track_name[BEATBOX_TRACK_NAME_MAX];
    bool sd_mounted;
    char sd_status[48];
    int volume;                     /* 0..100 */
    bool led_power;
    beatbox_led_mode_t led_mode;
    uint16_t led_hue;               /* 0..360 */
    uint8_t led_saturation;         /* 0..100 */
    uint8_t led_brightness;         /* 5..100 */
    bool beat_use_custom_color;
} player_status_t;

typedef void (*player_state_sync_cb_t)(void);

void player_state_init(void);
void player_state_register_sync_cb(player_state_sync_cb_t cb);
void player_state_get_status(player_status_t *out);
bool player_state_get_track_name(int index, char *out_buf, size_t buf_len);

void player_state_set_playing(bool playing, bool notify_sync);
void player_state_toggle_play(bool notify_sync);
void player_state_next_track(bool notify_sync);
void player_state_prev_track(bool notify_sync);
void player_state_select_track(int index, bool auto_play, bool notify_sync);
bool player_state_select_track_by_name(const char *name, bool auto_play, bool notify_sync);

void player_state_set_volume(int volume, bool notify_sync);
void player_state_adjust_volume(int delta, bool notify_sync);

void player_state_set_led_power(bool power, bool notify_sync);
void player_state_toggle_led_power(bool notify_sync);
bool player_state_set_led_mode(beatbox_led_mode_t mode, bool notify_sync);
bool player_state_cycle_led_mode(bool notify_sync);
bool player_state_set_led_hsv(int hue, int saturation, bool from_app, bool notify_sync);
bool player_state_set_led_brightness(int brightness, bool notify_sync);

void player_state_set_sd_tracks(bool mounted, const char *status,
                                char names[][BEATBOX_TRACK_NAME_MAX], int count,
                                bool notify_sync);

void player_state_save_prefs(void);
const char *player_state_mode_to_str(beatbox_led_mode_t mode);
beatbox_led_mode_t player_state_str_to_mode(const char *str);

#ifdef __cplusplus
}
#endif
