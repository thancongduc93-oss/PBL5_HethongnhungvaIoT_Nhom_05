#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t app_pm_init(void);
esp_err_t app_pm_lock_acquire(void);
esp_err_t app_pm_lock_release(void);
bool app_pm_is_locked(void);
void app_pm_get_stats(uint32_t *count, int64_t *time_ms);
void app_pm_dump_stats(void);

#ifdef __cplusplus
}
#endif

