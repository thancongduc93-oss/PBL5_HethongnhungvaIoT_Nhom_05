#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t btn_input_init(void);
bool btn_input_is_ready(void);

#ifdef __cplusplus
}
#endif
