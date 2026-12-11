#pragma once
/* ThingPulse ePulse Feather + 3.5" display/capacitive touch FeatherWing (V2.0.1):
 * board constants used by main/ */
#include "driver/gpio.h"
#include "esp_attr.h"

#define BSP_BOARD_NAME   "thingpulse_epulse_35"
#define BSP_MANUFACTURER "ThingPulse"    /* HA device page (issue #122) */
#define BSP_MODEL        "ePulse Feather 3in5 FeatherWing"   /* no '.': HA splits project_name at it */
#define BSP_H_RES        320            /* native portrait (ILI9488) */
#define BSP_V_RES        480
#define BSP_DRAW_LINES   40             /* LVGL draw buffer height */
#define BSP_BUTTON_GPIO  GPIO_NUM_0     /* BOOT, low when pressed */
#define BSP_HAS_IMU      0
#define BSP_PANEL_GAP_X  0
#define BSP_PANEL_GAP_Y  0
#define BSP_HA_STACK     12288            /* the HA task (also rebuilds the UI) */
#define BSP_BIG_BSS      EXT_RAM_BSS_ATTR   /* large static buffers: PSRAM */

/* pins */
#define BSP_PIN_SCLK     GPIO_NUM_5
#define BSP_PIN_MOSI     GPIO_NUM_18
#define BSP_PIN_MISO     GPIO_NUM_19
#define BSP_PIN_LCD_CS   GPIO_NUM_15
#define BSP_PIN_LCD_DC   GPIO_NUM_2
#define BSP_PIN_LCD_RST  GPIO_NUM_4
#define BSP_PIN_LCD_BL   GPIO_NUM_32
#define BSP_PIN_I2C_SDA  GPIO_NUM_23
#define BSP_PIN_I2C_SCL  GPIO_NUM_22
#define BSP_TOUCH_ADDR   0x38           /* FT6236 */

/* touch orientation relative to the panel (FT6236 on the 3.5" wing) */
#define BSP_TOUCH_SWAP_XY  0
#define BSP_TOUCH_MIRROR_X 0
#define BSP_TOUCH_MIRROR_Y 0
/* write-only SPI through the GPIO matrix: 40 MHz (was 27). A full 18-bit frame still takes
 * ~90 ms, so pages snap instead of sliding (BSP_PAGE_ANIM_MS) */
#define BSP_LCD_PIXEL_CLOCK_HZ (40 * 1000 * 1000)
#define BSP_PAGE_ANIM_MS 0
