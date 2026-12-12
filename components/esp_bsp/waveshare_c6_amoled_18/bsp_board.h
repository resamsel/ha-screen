#pragma once
/* Waveshare ESP32-C6-Touch-AMOLED-1.8 (V2: CO5300 + CST820; V1: SH8601 + FT3168): board constants
 * used by main/ */
#include "driver/gpio.h"

#define BSP_BOARD_NAME   "waveshare_c6_amoled_18"
#define BSP_MANUFACTURER "Waveshare"    /* HA device page (issue #122) */
#define BSP_MODEL        "ESP32-C6-Touch-AMOLED-1in8"   /* no '.': HA splits project_name at it */
#define BSP_H_RES        368            /* native portrait */
#define BSP_V_RES        448
#define BSP_DRAW_LINES   20             /* LVGL draw buffer height (even: the panel takes even areas; small: no PSRAM) */
#define BSP_DRAW_DOUBLE  0              /* one draw buffer: the turning panel has its own (bsp_display.c) */
#define BSP_BUTTON_GPIO  GPIO_NUM_9     /* BOOT, low when pressed */
#define BSP_HAS_IMU      1              /* QMI8658 */
#define BSP_HAS_BATTERY  1              /* AXP2101 fuel gauge (bsp_battery.c, issue #133) */
#define BSP_IMU_TURN     3              /* its axes are a quarter turn off the panel's (bsp_qmi8658.c) */
#define BSP_PANEL_GAP_X  0              /* the CO5300's offset is set by bsp_display_init itself */
#define BSP_PANEL_GAP_Y  0
#define BSP_EVEN_AREAS   1              /* flushed areas start and end on even pixels (QSPI AMOLED) */
#define BSP_HA_STACK     8192           /* the HA task (also rebuilds the UI; grid pages): ~3.5 KB used */
#define BSP_LVGL_STACK   6144           /* ~2.1 KB used; no PSRAM, every KB counts */
#define BSP_API_STACK    6144           /* the ESPHome API task: ~4.1 KB used */
#define BSP_BIG_BSS                     /* large static buffers: internal RAM (no PSRAM) */

/* pins */
#define BSP_PIN_LCD_CS    GPIO_NUM_5
#define BSP_PIN_LCD_PCLK  GPIO_NUM_0
#define BSP_PIN_LCD_D0    GPIO_NUM_1
#define BSP_PIN_LCD_D1    GPIO_NUM_2
#define BSP_PIN_LCD_D2    GPIO_NUM_3
#define BSP_PIN_LCD_D3    GPIO_NUM_4
#define BSP_PIN_TP_INT    GPIO_NUM_15
#define BSP_PIN_I2C_SDA   GPIO_NUM_8
#define BSP_PIN_I2C_SCL   GPIO_NUM_7
#define BSP_LCD_SPI_HOST  SPI2_HOST

/* I2C devices */
#define BSP_ADDR_CST820   0x15          /* V2 touch */
#define BSP_ADDR_FT3168   0x38          /* V1 touch (FT5x06 protocol) */
#define BSP_ADDR_AXP2101  0x34          /* power management, battery fuel gauge */
/* TCA9554 IO expander: the panel's and the touch controller's reset lines */
#define BSP_EXP_LCD_RST   (1u << 4)
#define BSP_EXP_TP_RST    (1u << 5)
#define BSP_CO5300_X_GAP  16            /* the CO5300's 368 px side sits 16 px into its RAM */

/* ~320 ppi with rounded corners: bigger config panel text and rows, content kept off the corners
 * (main.c) */
#define BSP_UI_SCALE     140            /* percent: config panel and dashboard chooser */
#define BSP_CORNER_R     48             /* px: radius of the screen corners; corner cards keep their text clear of it */
#define BSP_SAFE_INSET   14             /* px: the config rows' text, further from the sides */
#define BSP_CORNER_PAD   32             /* px: status icons, page title, config header further in */
