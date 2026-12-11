#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_sntp.h"

#include "esp_rmaker_core.h"
#include "esp_rmaker_standard_params.h"
#include "esp_rmaker_standard_devices.h"
#include "esp_rmaker_standard_types.h"
#include "esp_rmaker_ota.h"
#include "esp_rmaker_schedule.h"
#include "esp_rmaker_scenes.h"
#include "esp_rmaker_time_sync.h"

#include "app_network.h"
#include "app_storage.h"
#include "app_insights.h"
#include "esp_diagnostics.h"
#include "esp_diagnostics_variables.h"
#include "esp_diagnostics_metrics.h"
#include "esp_insights.h"

#include "board_beatbox_c3.h"
#include "player_state.h"
#include "audio_player.h"
#include "led_controller.h"
#include "btn_input.h"
#include "app_pm.h"
#include "app_priv.h"

static const char *TAG = "beatbox_main";

#if CONFIG_DIAG_ENABLE_METRICS
#ifdef CONFIG_ESP_INSIGHTS_META_VERSION_10
#define BB_METRICS_ADD_UINT(tag, key, val)  esp_diag_metrics_add_uint(key, val)
#define BB_METRICS_ADD_UNIT(tag, key, unit) esp_diag_metrics_add_unit(key, unit)
#else
#define BB_METRICS_ADD_UINT(tag, key, val)  esp_diag_metrics_report_uint(tag, key, val)
#define BB_METRICS_ADD_UNIT(tag, key, unit) esp_diag_metrics_add_unit(key, unit)
#endif
#endif

static esp_rmaker_device_t *s_beatbox_dev = NULL;
static TaskHandle_t s_rmaker_task_handle = NULL;
static volatile bool s_rmaker_started = false;

#if CONFIG_ESP_INSIGHTS_ENABLED
static bool should_skip_diag_log_tag(const char *tag)
{
    return (strcmp(tag, "esp_mqtt_glue") == 0 ||
            strcmp(tag, "esp_insights") == 0 ||
            strcmp(tag, "esp_diag") == 0 ||
            strcmp(tag, "diag_data_store") == 0 ||
            strcmp(tag, "heap_metrics") == 0 ||
            strcmp(tag, "wifi_metrics") == 0 ||
            strcmp(tag, "esp_rmaker_work_queue") == 0);
}

void __wrap_esp_log(esp_log_config_t config, const char *tag, const char *format, ...)
{
    static volatile bool s_in_diag_log = false;
    va_list args;
    va_start(args, format);
    esp_log_level_t level = (esp_log_level_t)config.opts.log_level;
    if (!config.opts.constrained_env &&
        (level == ESP_LOG_ERROR || level == ESP_LOG_WARN) &&
        tag && format && !xPortInIsrContext() &&
        !s_in_diag_log && !should_skip_diag_log_tag(tag)) {
        s_in_diag_log = true;
        va_list diag_args;
        va_copy(diag_args, args);
        esp_diag_log_write(level, tag, format, diag_args);
        va_end(diag_args);
        s_in_diag_log = false;
    }
    esp_log_va(config, tag, format, args);
    va_end(args);
}
#endif

/* Static storage required by esp_rmaker_param_add_valid_str_list (stores raw pointer!) */
static const char *s_led_mode_list[] = {"Beat Sync", "Rainbow", "Chill"};
static char s_rmaker_track_bufs[BEATBOX_RMAKER_MAX_TRACKS][BEATBOX_TRACK_NAME_MAX];
static const char *s_rmaker_track_ptrs[BEATBOX_RMAKER_MAX_TRACKS];
static const char *s_no_sd_list[] = {"No SD Card"};

static int s_last_rmaker_track_count = -1;

static void notify_rmaker_sync(void)
{
    if (s_rmaker_task_handle) {
        xTaskNotifyGive(s_rmaker_task_handle);
    }
}

static void log_system_insights_snapshot(const char *ev_tag, bool check_health)
{
    static uint32_t s_status_cycle = 1;
    player_status_t st;
    player_state_get_status(&st);
    uint32_t free_heap = esp_get_free_heap_size();

    wifi_ap_record_t ap_info;
    bool has_ap = (esp_wifi_sta_get_ap_info(&ap_info) == ESP_OK);
    int rssi = has_ap ? ap_info.rssi : -100;

    const char *led_s = st.led_power ? player_state_mode_to_str(st.led_mode) : "OFF";
    const char *trk_s = (st.current_track_name[0] != '\0') ? st.current_track_name : "NoSD";

    if (ev_tag && strcmp(ev_tag, "SYS_STATE") == 0) {
        ESP_DIAG_EVENT("SYS_STATE", "%s %s Vol:%d LED:%s Bri:%u",
                       st.is_playing ? "PLAY" : "PAUSE", trk_s, st.volume, led_s, st.led_brightness);
        return;
    }

    uint32_t sleep_cnt = 0;
    int64_t sleep_ms = 0;
    app_pm_get_stats(&sleep_cnt, &sleep_ms);

    ESP_DIAG_EVENT("SYS_STATUS", "[%lu] %s Vol:%d LED:%s Bri:%u Heap:%luKB RSSI:%d dBm Slp:%lu/%lums",
                   (unsigned long)s_status_cycle,
                   st.is_playing ? "PLAY" : "PAUSE", st.volume, led_s, st.led_brightness,
                   (unsigned long)(free_heap / 1024), rssi,
                   (unsigned long)sleep_cnt, (unsigned long)(uint32_t)sleep_ms);

    if (check_health) {
        if (!st.sd_mounted) {
            ESP_LOGE("SD_ERR", "The nho SD chua gan hoac mat ket noi");
        } else if (st.track_count == 0) {
            ESP_LOGW("SD_WARN", "The nho SD khong co file .wav");
        }

        if (free_heap < 55000) {
            ESP_LOGW("MEM_MON", "RAM trong thap: %lu KB", (unsigned long)(free_heap / 1024));
        }

        if (st.is_playing && st.volume >= 90) {
            ESP_LOGW("AUDIO_MON", "Am luong cao (%d/100) - chu y nguon 5V", st.volume);
        }

        if (has_ap && rssi < -70) {
            ESP_LOGW("WIFI_MON", "Tin hieu Wi-Fi yeu (RSSI=%d dBm)", rssi);
        }

        if (s_status_cycle % 2 == 0) {
            ESP_LOGW("SYS_MON", "Giam sat he thong [%lu]: Heap=%luKB RSSI=%d dBm",
                     (unsigned long)s_status_cycle, (unsigned long)(free_heap / 1024), rssi);
        }
    }

    s_status_cycle++;
}

#if CONFIG_DIAG_ENABLE_VARIABLES
/* ESP Insights Variables UI double-applies the browser's +07:00 offset on LAST UPDATED AT
 * while Node Report and Metrics display UTC->local accurately. Compensate -7h ONLY on
 * variable timestamps so system UTC clock (TLS/MQTT/Metrics/Logs) remains untouched. */
static void add_insights_var_str(const char *key, const char *val)
{
    if (!key || !val) {
        return;
    }
    uint64_t ts = esp_diag_timestamp_get();
    const uint64_t offset_us = 7ULL * 3600ULL * 1000000ULL;
    if (ts > (1546300800000000ULL + offset_us)) {
        ts -= offset_us;
    }
    esp_diag_variable_add(ESP_DIAG_DATA_TYPE_STR, key, val, strlen(val), ts);
}
#endif

void app_update_insights_variables(void)
{
#if CONFIG_DIAG_ENABLE_VARIABLES || CONFIG_DIAG_ENABLE_METRICS
    if (!esp_rmaker_time_check()) {
        return;
    }

    uint32_t sleep_cnt = 0;
    int64_t sleep_ms = 0;
    app_pm_get_stats(&sleep_cnt, &sleep_ms);
    uint32_t sleep_ms_u32 = (sleep_ms > 0) ? (uint32_t)sleep_ms : 0U;

#if CONFIG_DIAG_ENABLE_VARIABLES
    player_status_t st;
    player_state_get_status(&st);

    char bri_buf[16], vol_buf[16], up_buf[32], heap_buf[32];
    char sleep_cnt_buf[24], sleep_ms_buf[32];
    snprintf(bri_buf, sizeof(bri_buf), "%u%%", st.led_brightness);
    snprintf(vol_buf, sizeof(vol_buf), "%d%%", st.volume);
    uint32_t up = (uint32_t)(esp_timer_get_time() / 1000000ULL);
    snprintf(up_buf, sizeof(up_buf), "%lu s", (unsigned long)up);
    snprintf(heap_buf, sizeof(heap_buf), "%lu bytes", (unsigned long)esp_get_free_heap_size());
    snprintf(sleep_cnt_buf, sizeof(sleep_cnt_buf), "%lu", (unsigned long)sleep_cnt);
    snprintf(sleep_ms_buf, sizeof(sleep_ms_buf), "%lu ms (%lu s)",
             (unsigned long)sleep_ms_u32, (unsigned long)(sleep_ms_u32 / 1000U));

    const char *trk = (st.current_track_name[0] != '\0') ? st.current_track_name : "None";

    add_insights_var_str("v2_power", st.led_power ? "ON" : "OFF");
    add_insights_var_str("v2_led_mode", player_state_mode_to_str(st.led_mode));
    add_insights_var_str("v2_brightness", bri_buf);
    add_insights_var_str("v2_playing", st.is_playing ? "PLAYING" : "PAUSED");
    add_insights_var_str("v2_track", trk);
    add_insights_var_str("v2_volume", vol_buf);
    add_insights_var_str("v2_sd_status", st.sd_status);
    add_insights_var_str("v2_pm_mode", app_pm_is_locked() ? "ACTIVE (160MHz)" : "SLEEP (10MHz)");
    add_insights_var_str("v2_sleep_cnt", sleep_cnt_buf);
    add_insights_var_str("v2_sleep_ms", sleep_ms_buf);
    add_insights_var_str("v2_free_heap", heap_buf);
    add_insights_var_str("v2_uptime", up_buf);
#endif

#if CONFIG_DIAG_ENABLE_METRICS
    BB_METRICS_ADD_UINT("pm", "pm_sleep_cnt", sleep_cnt);
    BB_METRICS_ADD_UINT("pm", "pm_sleep_ms", sleep_ms_u32);
#endif
#endif
}

static void register_insights_variables(void)
{
#if CONFIG_DIAG_ENABLE_VARIABLES
    esp_diag_variable_register("beatbox", "v2_power", "LED Power", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("beatbox", "v2_led_mode", "LED Mode", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("beatbox", "v2_brightness", "LED Brightness", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("beatbox", "v2_playing", "Playback", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("beatbox", "v2_track", "Current Track", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("beatbox", "v2_volume", "Speaker Volume", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("beatbox", "v2_sd_status", "SD Card Status", "BeatBox Smart Light", ESP_DIAG_DATA_TYPE_STR);

    esp_diag_variable_register("system", "v2_pm_mode", "Power Mode", "System", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("system", "v2_sleep_cnt", "Light Sleep Count", "System", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("system", "v2_sleep_ms", "Light Sleep Time", "System", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("system", "v2_free_heap", "Free Heap", "System", ESP_DIAG_DATA_TYPE_STR);
    esp_diag_variable_register("system", "v2_uptime", "Uptime", "System", ESP_DIAG_DATA_TYPE_STR);
#endif

#if CONFIG_DIAG_ENABLE_METRICS
    esp_diag_metrics_register("pm", "pm_sleep_cnt", "Light Sleep Count", "Power Management", ESP_DIAG_DATA_TYPE_UINT);
    BB_METRICS_ADD_UNIT("pm", "pm_sleep_cnt", "times");
    esp_diag_metrics_register("pm", "pm_sleep_ms", "Light Sleep Time", "Power Management", ESP_DIAG_DATA_TYPE_UINT);
    BB_METRICS_ADD_UNIT("pm", "pm_sleep_ms", "ms");
#endif

    app_update_insights_variables();
}

static void refresh_rmaker_track_dropdown(esp_rmaker_param_t *trk_p, int track_count)
{
    if (!trk_p) {
        return;
    }
    int rm_count = (track_count > BEATBOX_RMAKER_MAX_TRACKS) ? BEATBOX_RMAKER_MAX_TRACKS : track_count;
    if (rm_count > 0) {
        for (int i = 0; i < rm_count; i++) {
            player_state_get_track_name(i, s_rmaker_track_bufs[i], BEATBOX_TRACK_NAME_MAX);
            s_rmaker_track_ptrs[i] = s_rmaker_track_bufs[i];
        }
        esp_rmaker_param_add_valid_str_list(trk_p, s_rmaker_track_ptrs, (uint8_t)rm_count);
    } else {
        esp_rmaker_param_add_valid_str_list(trk_p, s_no_sd_list, 1);
    }
    s_last_rmaker_track_count = track_count;
}

static void sync_state_to_rainmaker(void)
{
    if (!s_rmaker_started || !s_beatbox_dev) {
        return;
    }

    player_status_t st;
    player_state_get_status(&st);

    esp_rmaker_param_t *p_pwr  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, ESP_RMAKER_DEF_POWER_NAME);
    esp_rmaker_param_t *p_play = esp_rmaker_device_get_param_by_name(s_beatbox_dev, "Play Music");
    esp_rmaker_param_t *p_now  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, "Now Playing");
    esp_rmaker_param_t *p_trk  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, "Track");
    esp_rmaker_param_t *p_vol  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, "Volume");
    esp_rmaker_param_t *p_mod  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, "LED Mode");
    esp_rmaker_param_t *p_bri  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, ESP_RMAKER_DEF_BRIGHTNESS_NAME);
    esp_rmaker_param_t *p_hue  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, ESP_RMAKER_DEF_HUE_NAME);
    esp_rmaker_param_t *p_sat  = esp_rmaker_device_get_param_by_name(s_beatbox_dev, ESP_RMAKER_DEF_SATURATION_NAME);

    if (p_trk && st.track_count != s_last_rmaker_track_count) {
        refresh_rmaker_track_dropdown(p_trk, st.track_count);
    }

    const char *cur_name = (st.current_track_name[0] != '\0') ? st.current_track_name : "No SD Card";

    if (p_pwr)  esp_rmaker_param_update(p_pwr, esp_rmaker_bool(st.led_power));
    if (p_play) esp_rmaker_param_update(p_play, esp_rmaker_bool(st.is_playing));
    if (p_now)  esp_rmaker_param_update(p_now, esp_rmaker_str(cur_name));
    if (p_trk)  esp_rmaker_param_update(p_trk, esp_rmaker_str(cur_name));
    if (p_vol)  esp_rmaker_param_update(p_vol, esp_rmaker_int(st.volume));
    if (p_mod)  esp_rmaker_param_update(p_mod, esp_rmaker_str(player_state_mode_to_str(st.led_mode)));
    if (p_bri)  esp_rmaker_param_update(p_bri, esp_rmaker_int(st.led_brightness));
    if (p_hue)  esp_rmaker_param_update(p_hue, esp_rmaker_int(st.led_hue));
    if (p_sat)  esp_rmaker_param_update_and_report(p_sat, esp_rmaker_int(st.led_saturation));

    player_state_save_prefs();
}

static int param_write_priority(const char *name)
{
    if (!name) {
        return 5;
    }
    if (strcmp(name, ESP_RMAKER_DEF_POWER_NAME) == 0) {
        return 0;
    }
    if (strcmp(name, "LED Mode") == 0) {
        return 1;
    }
    if (strcmp(name, ESP_RMAKER_DEF_BRIGHTNESS_NAME) == 0 ||
        strcmp(name, ESP_RMAKER_DEF_HUE_NAME) == 0 ||
        strcmp(name, ESP_RMAKER_DEF_SATURATION_NAME) == 0) {
        return 2;
    }
    if (strcmp(name, "Volume") == 0 || strcmp(name, "Track") == 0) {
        return 3;
    }
    if (strcmp(name, "Play Music") == 0 ||
        strcmp(name, "Next") == 0 ||
        strcmp(name, "Prev") == 0) {
        return 4;
    }
    return 5;
}

static esp_rmaker_param_val_t apply_single_param_write(const esp_rmaker_param_t *param,
                                                       esp_rmaker_param_val_t val,
                                                       const char *src_tag,
                                                       bool *out_applied)
{
    const char *name = esp_rmaker_param_get_name(param);
    esp_rmaker_param_val_t effective_val = val;

    if (strcmp(name, ESP_RMAKER_DEF_POWER_NAME) == 0) {
        ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: LED Power = %s", src_tag, val.val.b ? "ON" : "OFF");
        player_state_set_led_power(val.val.b, false);
        *out_applied = true;
    } else if (strcmp(name, "Play Music") == 0) {
        ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Play Music = %s", src_tag, val.val.b ? "PLAY" : "PAUSE");
        player_state_set_playing(val.val.b, false);
        *out_applied = true;
    } else if (strcmp(name, "Track") == 0) {
        ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Chon bai = %s", src_tag, val.val.s ? val.val.s : "None");
        player_state_select_track_by_name(val.val.s, true, false);
        *out_applied = true;
    } else if (strcmp(name, "Next") == 0) {
        if (val.val.b) {
            ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Chuyen bai tiep (Next)", src_tag);
            player_state_next_track(false);
            *out_applied = true;
        }
        effective_val = esp_rmaker_bool(false);
    } else if (strcmp(name, "Prev") == 0) {
        if (val.val.b) {
            ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Chuyen bai truoc (Prev)", src_tag);
            player_state_prev_track(false);
            *out_applied = true;
        }
        effective_val = esp_rmaker_bool(false);
    } else if (strcmp(name, "Volume") == 0) {
        ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Am luong = %d/100", src_tag, val.val.i);
        player_state_set_volume(val.val.i, false);
        *out_applied = true;
    } else if (strcmp(name, "LED Mode") == 0) {
        if (player_state_set_led_mode(player_state_str_to_mode(val.val.s), false)) {
            ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Che do LED = %s", src_tag, val.val.s ? val.val.s : "Unknown");
            *out_applied = true;
        } else {
            player_status_t cur;
            player_state_get_status(&cur);
            effective_val = esp_rmaker_str(player_state_mode_to_str(cur.led_mode));
        }
    } else if (strcmp(name, ESP_RMAKER_DEF_BRIGHTNESS_NAME) == 0) {
        if (player_state_set_led_brightness(val.val.i, false)) {
            ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Do sang = %d/100", src_tag, val.val.i);
            *out_applied = true;
        } else {
            player_status_t cur;
            player_state_get_status(&cur);
            effective_val = esp_rmaker_int(cur.led_brightness);
        }
    } else if (strcmp(name, ESP_RMAKER_DEF_HUE_NAME) == 0) {
        if (player_state_set_led_hsv(val.val.i, -1, true, false)) {
            ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Mau Hue = %d", src_tag, val.val.i);
            *out_applied = true;
        } else {
            player_status_t cur;
            player_state_get_status(&cur);
            effective_val = esp_rmaker_int(cur.led_hue);
        }
    } else if (strcmp(name, ESP_RMAKER_DEF_SATURATION_NAME) == 0) {
        if (player_state_set_led_hsv(-1, val.val.i, true, false)) {
            ESP_DIAG_EVENT("RMAKER_APP", "%s dieu khien: Do bao hoa Sat = %d/100", src_tag, val.val.i);
            *out_applied = true;
        } else {
            player_status_t cur;
            player_state_get_status(&cur);
            effective_val = esp_rmaker_int(cur.led_saturation);
        }
    }

    return effective_val;
}

static esp_err_t beatbox_bulk_write_cb(const esp_rmaker_device_t *device,
                                        const esp_rmaker_param_write_req_t write_req[],
                                        uint8_t count, void *priv_data, esp_rmaker_write_ctx_t *ctx)
{
    (void)device;
    (void)priv_data;
    const char *src_tag = (ctx && ctx->src == ESP_RMAKER_REQ_SRC_SCENE_ACTIVATE) ? "Scene" : "App";
    const esp_rmaker_param_t *last_param = NULL;
    esp_rmaker_param_val_t last_val = {0};
    bool any_applied = false;

    for (int prio = 0; prio <= 5; prio++) {
        for (uint8_t i = 0; i < count; i++) {
            const esp_rmaker_param_t *param = write_req[i].param;
            const char *name = esp_rmaker_param_get_name(param);
            if (param_write_priority(name) != prio) {
                continue;
            }
            bool applied = false;
            esp_rmaker_param_val_t effective_val =
                apply_single_param_write(param, write_req[i].val, src_tag, &applied);
            if (applied) {
                any_applied = true;
            }
            esp_rmaker_param_update(param, effective_val);
            last_param = param;
            last_val = effective_val;
        }
    }

    if (last_param != NULL) {
        esp_rmaker_param_update_and_report(last_param, last_val);
    }
    if (any_applied) {
        notify_rmaker_sync();
    }
    return ESP_OK;
}

static void network_rmaker_task(void *arg)
{
    (void)arg;
    app_network_init();

    esp_rmaker_config_t rainmaker_cfg = {
        .enable_time_sync = true,
    };
    esp_rmaker_node_t *node = esp_rmaker_node_init(&rainmaker_cfg, "BeatBox Smart Light", "Lightbulb");
    if (!node) {
        ESP_LOGE(TAG, "esp_rmaker_node_init failed!");
        vTaskDelete(NULL);
        return;
    }

    player_status_t st;
    player_state_get_status(&st);

    /* Unified Single Device Card: BeatBox Smart Light */
    s_beatbox_dev = esp_rmaker_lightbulb_device_create("BeatBox Smart Light", NULL, st.led_power);
    esp_rmaker_device_add_bulk_cb(s_beatbox_dev, beatbox_bulk_write_cb, NULL);

    /* Music Player & custom LED controls: keep param_type NULL so RainMaker GVA
     * / Google Home only parses the 5 standard lightbulb params cleanly without
     * esp.param.light-mode (expects int 0..2) or extra trait schema failures. */
    esp_rmaker_param_t *play_p = esp_rmaker_param_create("Play Music", NULL,
                                                         esp_rmaker_bool(st.is_playing),
                                                         PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(play_p, ESP_RMAKER_UI_TOGGLE);
    esp_rmaker_device_add_param(s_beatbox_dev, play_p);

    const char *trk_init = (st.current_track_name[0] != '\0') ? st.current_track_name : "No SD Card";
    /* Use NULL param_type so RainMaker does not overwrite device card title */
    esp_rmaker_param_t *now_p = esp_rmaker_param_create("Now Playing", NULL,
                                                        esp_rmaker_str(trk_init), PROP_FLAG_READ);
    esp_rmaker_param_add_ui_type(now_p, ESP_RMAKER_UI_TEXT);
    esp_rmaker_device_add_param(s_beatbox_dev, now_p);

    esp_rmaker_param_t *trk_p = esp_rmaker_param_create("Track", NULL,
                                                        esp_rmaker_str(trk_init),
                                                        PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(trk_p, ESP_RMAKER_UI_DROPDOWN);
    refresh_rmaker_track_dropdown(trk_p, st.track_count);
    esp_rmaker_device_add_param(s_beatbox_dev, trk_p);

    esp_rmaker_param_t *next_p = esp_rmaker_param_create("Next", NULL,
                                                         esp_rmaker_bool(false),
                                                         PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(next_p, ESP_RMAKER_UI_TRIGGER);
    esp_rmaker_device_add_param(s_beatbox_dev, next_p);

    esp_rmaker_param_t *prev_p = esp_rmaker_param_create("Prev", NULL,
                                                         esp_rmaker_bool(false),
                                                         PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(prev_p, ESP_RMAKER_UI_TRIGGER);
    esp_rmaker_device_add_param(s_beatbox_dev, prev_p);

    esp_rmaker_param_t *vol_p = esp_rmaker_param_create("Volume", NULL,
                                                        esp_rmaker_int(st.volume),
                                                        PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(vol_p, ESP_RMAKER_UI_SLIDER);
    esp_rmaker_param_add_bounds(vol_p, esp_rmaker_int(0), esp_rmaker_int(100), esp_rmaker_int(5));
    esp_rmaker_device_add_param(s_beatbox_dev, vol_p);

    /* 8-LED WS2812 controls */
    esp_rmaker_param_t *mode_p = esp_rmaker_param_create("LED Mode", NULL,
                                                         esp_rmaker_str(player_state_mode_to_str(st.led_mode)),
                                                         PROP_FLAG_READ | PROP_FLAG_WRITE);
    esp_rmaker_param_add_ui_type(mode_p, ESP_RMAKER_UI_DROPDOWN);
    esp_rmaker_param_add_valid_str_list(mode_p, s_led_mode_list, 3);
    esp_rmaker_device_add_param(s_beatbox_dev, mode_p);

    esp_rmaker_param_t *bri_p = esp_rmaker_brightness_param_create(ESP_RMAKER_DEF_BRIGHTNESS_NAME, st.led_brightness);
    esp_rmaker_param_add_bounds(bri_p, esp_rmaker_int(5), esp_rmaker_int(100), esp_rmaker_int(5));
    esp_rmaker_device_add_param(s_beatbox_dev, bri_p);
    esp_rmaker_device_add_param(s_beatbox_dev, esp_rmaker_hue_param_create(ESP_RMAKER_DEF_HUE_NAME, st.led_hue));
    esp_rmaker_device_add_param(s_beatbox_dev, esp_rmaker_saturation_param_create(ESP_RMAKER_DEF_SATURATION_NAME, st.led_saturation));

    esp_rmaker_node_add_device(node, s_beatbox_dev);

    /* Standard services & ESP Insights */
    esp_rmaker_ota_enable_default();
    esp_rmaker_timezone_service_enable();
    esp_rmaker_schedule_enable();
    esp_rmaker_scenes_enable();

    app_insights_enable();
    register_insights_variables();

    app_network_set_custom_pop("abcd1234");
    esp_rmaker_local_ctrl_set_pop("abcd1234");
    esp_rmaker_start();
    s_rmaker_started = true;

    esp_err_t err = app_network_start(POP_TYPE_CUSTOM);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "POP_TYPE_CUSTOM failed, fallback POP_TYPE_MAC");
        err = app_network_start(POP_TYPE_MAC);
    }

    if (err == ESP_OK) {
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_setservername(1, "time.google.com");
        esp_sntp_setservername(2, "time.cloudflare.com");
        esp_sntp_setservername(3, "time.windows.com");

        int sntp_wait = 0;
        while (!esp_rmaker_time_check() && sntp_wait < 20) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            sntp_wait++;
        }
        esp_rmaker_time_set_timezone_posix("GMT0");
        setenv("TZ", "<+07>-7", 1);
        tzset();

        time_t now_t = time(NULL);
        struct tm tm_vn = {0}, tm_utc = {0};
        localtime_r(&now_t, &tm_vn);
        gmtime_r(&now_t, &tm_utc);
        char vn_str[32], utc_str[32];
        strftime(vn_str, sizeof(vn_str), "%d/%m/%Y %H:%M:%S", &tm_vn);
        strftime(utc_str, sizeof(utc_str), "%d/%m/%Y %H:%M:%S", &tm_utc);
        ESP_LOGI(TAG, "SNTP Time -> VN: %s | UTC: %s (epoch=%lld)", vn_str, utc_str, (long long)now_t);

        /* Wait for BLE provisioning to release BTDM RAM (~65 KB) before Insights
         * flush so MQTT TLS / user_mapping never OOM. */
        int ble_wait = 0;
        while (esp_get_free_heap_size() < 45000 && ble_wait < 24) {
            vTaskDelay(pdMS_TO_TICKS(500));
            ble_wait++;
        }

        char ip_str[20] = "0.0.0.0";
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (netif) {
            esp_netif_ip_info_t ip_info = {0};
            if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
                snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&ip_info.ip));
            }
        }
        app_pm_init();
        ESP_DIAG_EVENT("SYS_INIT", "Online IP:%s", ip_str);
        log_system_insights_snapshot("SYS_STATUS", true);
        app_update_insights_variables();
        esp_insights_send_data();
    } else {
        ESP_LOGW(TAG, "Wi-Fi chua ket noi -> Tiep tuc chay che do Offline doc lap");
        app_pm_init();
    }

    bool dirty_insights = false;
    int64_t last_change_us = 0;
    int64_t last_var_us = esp_timer_get_time();
    int64_t last_status_log_us = esp_timer_get_time();

    while (1) {
        TickType_t wait_ticks = dirty_insights ? pdMS_TO_TICKS(1000) : pdMS_TO_TICKS(15000);
        uint32_t notified = ulTaskNotifyTake(pdTRUE, wait_ticks);
        int64_t now_us = esp_timer_get_time();

        if (notified > 0) {
            sync_state_to_rainmaker();
            dirty_insights = true;
            last_change_us = now_us;
        }

        /* Flush final state 2s after last user interaction (never drops rapid clicks/sliders) */
        if (dirty_insights && (now_us - last_change_us) >= 2000000LL) {
            dirty_insights = false;
            last_var_us = now_us;
            if (esp_rmaker_time_check()) {
                log_system_insights_snapshot("SYS_STATE", false);
            }
            app_update_insights_variables();
            esp_insights_send_data();
            player_state_save_prefs();
        }

        /* Continuous 15s variable update + 30s status/warning/error log */
        if ((now_us - last_var_us) >= 15000000LL) {
            last_var_us = now_us;
            if (esp_rmaker_time_check() && (now_us - last_status_log_us) >= 30000000LL) {
                last_status_log_us = now_us;
                log_system_insights_snapshot("SYS_STATUS", true);
            }
            app_pm_dump_stats();
            app_update_insights_variables();
            esp_insights_send_data();
            player_state_save_prefs();
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "==================================================");
    ESP_LOGI(TAG, "  BeatBox Smart Light v2.0 (ESP32-C3 Offline+IoT) ");
    ESP_LOGI(TAG, "==================================================");

    /* 1. Initialize NVS & Central State */
    app_storage_init();
    player_state_init();
    player_state_register_sync_cb(notify_rmaker_sync);

    /* 2. Start Offline Hardware Pipelines FIRST (works immediately without Wi-Fi) */
    ESP_ERROR_CHECK(led_controller_init());
    ESP_ERROR_CHECK(audio_player_init());
    ESP_ERROR_CHECK(btn_input_init());

    /* 3. Start Network / RainMaker / HTTP / Insights in background task */
    xTaskCreate(network_rmaker_task, "rmaker_net", 8192, NULL, 3, &s_rmaker_task_handle);
}
