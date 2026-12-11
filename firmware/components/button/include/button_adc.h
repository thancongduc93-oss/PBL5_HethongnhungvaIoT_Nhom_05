#ifndef __IOT_BUTTON_ADC_H__
#define __IOT_BUTTON_ADC_H__

#include "driver/gpio.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef int adc1_channel_t;

#define ADC_BUTTON_COMBINE(channel, index) ((channel)<<8 | (index))
#define ADC_BUTTON_SPLIT_INDEX(data) ((uint32_t)(data)&0xff)
#define ADC_BUTTON_SPLIT_CHANNEL(data) (((uint32_t)(data) >> 8) & 0xff)

typedef struct {
    adc1_channel_t adc_channel;
    uint8_t button_index;
    uint16_t min;
    uint16_t max;
} button_adc_config_t;

#ifdef __cplusplus
}
#endif

#endif /**< __IOT_BUTTON_ADC_H__ */
