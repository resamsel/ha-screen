#pragma once
/* Waveshare ESP32-C6-Touch-LCD-1.47: board constants used by main/ */
#include "driver/gpio.h"

#define BSP_BOARD_NAME   "waveshare_c6_147"
#define BSP_MANUFACTURER "Waveshare"    /* HA device page (issue #122) */
#define BSP_MODEL        "ESP32-C6-Touch-LCD-1in47"   /* no '.': HA splits project_name at it */
#define BSP_H_RES        172            /* native portrait */
#define BSP_V_RES        320
#define BSP_DRAW_LINES   50             /* LVGL draw buffer height */
#define BSP_BUTTON_GPIO  GPIO_NUM_9     /* BOOT, low when pressed */
#define BSP_HAS_IMU      1              /* QMI8658 */
#define BSP_PANEL_GAP_X  34             /* the panel's 172 px side sits 34 px into the controller's 240 px RAM */
#define BSP_PANEL_GAP_Y  0
#define BSP_HA_STACK     8192            /* the HA task (also rebuilds the UI) */
#define BSP_BIG_BSS                     /* large static buffers: internal RAM */
