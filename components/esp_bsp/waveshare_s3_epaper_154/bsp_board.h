#pragma once
/* Waveshare ESP32-S3-ePaper-1.54 (V2): ESP32-S3-PICO-1, 8 MB flash, 8 MB PSRAM, 1.54" 200x200
 * black/white e-paper (SSD1681-class), no touch. Pins from Waveshare's V2 ESP-IDF examples. */
#include "driver/gpio.h"
#include "esp_attr.h"

#define BSP_BOARD_NAME   "waveshare_s3_epaper_154"
#define BSP_MANUFACTURER "Waveshare"    /* HA device page (issue #122) */
#define BSP_MODEL        "ESP32-S3-ePaper-1in54"   /* no '.': HA splits project_name at it */
#define BSP_H_RES        200
#define BSP_V_RES        200
#define BSP_DRAW_LINES   200            /* one full-screen LVGL buffer (PSRAM is plenty) */
#define BSP_DRAW_DOUBLE  0
#define BSP_BUTTON_GPIO  GPIO_NUM_0     /* BOOT, low when pressed: next page */
#define BSP_BUTTON2_GPIO GPIO_NUM_18    /* PWR, low when pressed: previous page */
#define BSP_HAS_IMU      0
#define BSP_HAS_TOUCH    0
#define BSP_EPAPER       1              /* no animations, light theme only */
#define BSP_HAS_POWER_OFF 1             /* bsp_power_off(): hold PWR (issue #124) */
#define BSP_HAS_BATTERY  1              /* bsp_battery.h: posted as sensor.<board>_battery */
#define BSP_HAS_SHTC3    1              /* bsp_shtc3.h: sensor.<board>_temperature, _humidity */
#define BSP_PANEL_GAP_X  0
#define BSP_PANEL_GAP_Y  0
#define BSP_HA_STACK     12288
#define BSP_BIG_BSS      EXT_RAM_BSS_ATTR   /* large static buffers: PSRAM */
#define BSP_PAGE_ANIM_MS 0                  /* e-paper: no slides, one refresh per page */

/* pins */
#define BSP_PIN_EPD_SCLK GPIO_NUM_12
#define BSP_PIN_EPD_MOSI GPIO_NUM_13
#define BSP_PIN_EPD_CS   GPIO_NUM_11
#define BSP_PIN_EPD_DC   GPIO_NUM_10
#define BSP_PIN_EPD_RST  GPIO_NUM_9
#define BSP_PIN_EPD_BUSY GPIO_NUM_8     /* high while the panel is busy */
#define BSP_PIN_EPD_PWR  GPIO_NUM_6     /* low = panel powered */
#define BSP_PIN_VBAT_PWR GPIO_NUM_17    /* high = keep the board on when running from battery */
#define BSP_PIN_AUDIO_PWR GPIO_NUM_42   /* low = audio powered (unused: kept off) */
#define BSP_PIN_I2C_SDA  GPIO_NUM_47    /* PCF85063 RTC, SHTC3 */
#define BSP_PIN_I2C_SCL  GPIO_NUM_48
