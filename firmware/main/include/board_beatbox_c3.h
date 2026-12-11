#pragma once

#include "driver/gpio.h"
#include "driver/spi_common.h"

/* =========================================================================
 * BeatBox Smart Light - Verified ESP32-C3-DevKitM-1 Pinout
 * - Keeps GPIO20/21 free for UART0 flashing & debug console
 * - Avoids GPIO2 strapping pin
 * ========================================================================= */

/* MicroSD Card over SPI2 */
#define BEATBOX_SD_HOST             SPI2_HOST
#define BEATBOX_SD_SCK_GPIO         GPIO_NUM_4
#define BEATBOX_SD_MISO_GPIO        GPIO_NUM_5
#define BEATBOX_SD_MOSI_GPIO        GPIO_NUM_6
#define BEATBOX_SD_CS_GPIO          GPIO_NUM_7
#define BEATBOX_SD_MOUNT_POINT      "/sdcard"
#define BEATBOX_SD_MAX_FREQ_KHZ     10000

/* MAX98357A I2S Amplifier */
#define BEATBOX_I2S_BCLK_GPIO       GPIO_NUM_0
#define BEATBOX_I2S_LRC_GPIO        GPIO_NUM_1
#define BEATBOX_I2S_DIN_GPIO        GPIO_NUM_3

/* 8-LED WS2812 5050 Straight Strip (DIN connected to GPIO8) */
#define BEATBOX_LED_GPIO            GPIO_NUM_8
#define BEATBOX_LED_NUM             8
#define BEATBOX_LED_FADE_MS         100
#define BEATBOX_LED_BLINK_MS        1500

/* 4 Physical Buttons Directly on ESP32-C3 GPIOs (Active LOW -> GND, internal pull-up)
 * Note: GPIO2 is a strapping pin (floating/high during boot is normal; do not hold button during reset). */
#define BEATBOX_BTN_PLAY_GPIO       GPIO_NUM_10
#define BEATBOX_BTN_NEXT_GPIO       GPIO_NUM_18
#define BEATBOX_BTN_PREV_GPIO       GPIO_NUM_19
#define BEATBOX_BTN_LED_GPIO        GPIO_NUM_2

#define BTN_IDX_PLAY_PAUSE          0   /* GPIO10: Short = Play/Pause, Hold = Toggle LED Power */
#define BTN_IDX_NEXT                1   /* GPIO18: Short = Next, Hold = Volume + */
#define BTN_IDX_PREV                2   /* GPIO19: Short = Prev, Hold = Volume - */
#define BTN_IDX_LED_MODE            3   /* GPIO2 : Short = Cycle LED Mode, Hold = Dimming */

/* Onboard BOOT Button Fallback (GPIO9 - safe after boot) */
#define BEATBOX_BOOT_BTN_GPIO       GPIO_NUM_9
#define BEATBOX_BOOT_ACTIVE_LEVEL   0

