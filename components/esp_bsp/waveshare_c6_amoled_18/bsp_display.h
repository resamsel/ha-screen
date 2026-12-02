#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "bsp_board.h"

/* max_transfer_sz: pixels per flush. The panel handle turns the picture itself (swap_xy/mirror), as
 * the QSPI controllers can't: see bsp_display.c */
void bsp_display_init(esp_lcd_panel_io_handle_t *io_handle, esp_lcd_panel_handle_t *panel_handle, size_t max_transfer_sz);
void bsp_display_brightness_init(void);
void bsp_display_set_brightness(uint8_t brightness);
uint8_t bsp_display_get_brightness(void);
