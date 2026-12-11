#include "app_pm.h"

#include <stdio.h>
#include "esp_log.h"
#include "esp_pm.h"
#include "esp_attr.h"
#include "sdkconfig.h"

#if CONFIG_PM_ENABLE

#define BEATBOX_MAX_CPU_FREQ_MHZ (160)
#define BEATBOX_MIN_CPU_FREQ_MHZ (10)

static const char *TAG = "app_pm";
static bool s_pm_initialized = false;
static bool s_pm_lock_acquired = false;
static esp_pm_lock_handle_t s_pm_cpu_lock = NULL;
static esp_pm_lock_handle_t s_pm_apb_lock = NULL;

#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
static volatile uint32_t s_light_sleep_count = 0;
static volatile int64_t s_light_sleep_time_us = 0;

static esp_err_t IRAM_ATTR light_sleep_enter_cb(int64_t sleep_time_us, void *arg)
{
    (void)sleep_time_us;
    (void)arg;
    return ESP_OK;
}

static esp_err_t IRAM_ATTR light_sleep_exit_cb(int64_t sleep_time_us, void *arg)
{
    (void)arg;
    if (sleep_time_us > 0) {
        s_light_sleep_count++;
        s_light_sleep_time_us += sleep_time_us;
    }
    return ESP_OK;
}
#endif

esp_err_t app_pm_init(void)
{
    if (s_pm_initialized) {
        return ESP_OK;
    }

    esp_pm_config_t pm_config = {
        .max_freq_mhz = BEATBOX_MAX_CPU_FREQ_MHZ,
        .min_freq_mhz = BEATBOX_MIN_CPU_FREQ_MHZ,
#if CONFIG_FREERTOS_USE_TICKLESS_IDLE
        .light_sleep_enable = true,
#endif
    };
    esp_err_t err = esp_pm_configure(&pm_config);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "esp_pm_configure failed: %s", esp_err_to_name(err));
        return err;
    }

    if (s_pm_cpu_lock == NULL) {
        esp_pm_lock_create(ESP_PM_CPU_FREQ_MAX, 0, "beatbox_cpu", &s_pm_cpu_lock);
    }
    if (s_pm_apb_lock == NULL) {
        esp_pm_lock_create(ESP_PM_APB_FREQ_MAX, 0, "beatbox_apb", &s_pm_apb_lock);
    }

#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
    esp_pm_sleep_cbs_register_config_t cbs_conf = {
        .enter_cb = light_sleep_enter_cb,
        .exit_cb = light_sleep_exit_cb,
    };
    esp_pm_light_sleep_register_cbs(&cbs_conf);
#endif

    s_pm_initialized = true;

    /* Apply initial state if lock was requested before PM init */
    if (s_pm_lock_acquired) {
        if (s_pm_cpu_lock) esp_pm_lock_acquire(s_pm_cpu_lock);
        if (s_pm_apb_lock) esp_pm_lock_acquire(s_pm_apb_lock);
    }

    ESP_LOGI(TAG, "PM initialized: %d-%d MHz, Light Sleep Enabled",
             BEATBOX_MIN_CPU_FREQ_MHZ, BEATBOX_MAX_CPU_FREQ_MHZ);
    return ESP_OK;
}

bool app_pm_is_locked(void)
{
    return s_pm_lock_acquired;
}

void app_pm_get_stats(uint32_t *count, int64_t *time_ms)
{
#if CONFIG_PM_LIGHT_SLEEP_CALLBACKS
    if (count) *count = s_light_sleep_count;
    if (time_ms) *time_ms = s_light_sleep_time_us / 1000;
#else
    if (count) *count = 0;
    if (time_ms) *time_ms = 0;
#endif
}

void app_pm_dump_stats(void)
{
#if CONFIG_PM_PROFILING
    printf("\n---------- ESP32-C3 PM Profiling ----------\n");
    esp_pm_dump_locks(stdout);
    printf("-------------------------------------------\n");
    fflush(stdout);
#endif
}

esp_err_t app_pm_lock_acquire(void)
{
    if (!s_pm_lock_acquired) {
        s_pm_lock_acquired = true;
        if (s_pm_initialized) {
            if (s_pm_cpu_lock) esp_pm_lock_acquire(s_pm_cpu_lock);
            if (s_pm_apb_lock) esp_pm_lock_acquire(s_pm_apb_lock);
        }
    }
    return ESP_OK;
}

esp_err_t app_pm_lock_release(void)
{
    if (s_pm_lock_acquired) {
        s_pm_lock_acquired = false;
        if (s_pm_initialized) {
            if (s_pm_cpu_lock) esp_pm_lock_release(s_pm_cpu_lock);
            if (s_pm_apb_lock) esp_pm_lock_release(s_pm_apb_lock);
        }
    }
    return ESP_OK;
}

#else

esp_err_t app_pm_init(void) { return ESP_OK; }
bool app_pm_is_locked(void) { return false; }
void app_pm_get_stats(uint32_t *count, int64_t *time_ms)
{
    if (count) *count = 0;
    if (time_ms) *time_ms = 0;
}
esp_err_t app_pm_lock_acquire(void) { return ESP_OK; }
esp_err_t app_pm_lock_release(void) { return ESP_OK; }
void app_pm_dump_stats(void) {}

#endif

