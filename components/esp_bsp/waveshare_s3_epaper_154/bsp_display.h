#pragma once
#include <stdint.h>
#include <stddef.h>
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "bsp_board.h"

/* e-paper behind the esp_lcd interface; max_transfer_sz is unused (one 1-bit frame buffer) */
void bsp_display_init(esp_lcd_panel_io_handle_t *io_handle, esp_lcd_panel_handle_t *panel_handle, size_t max_transfer_sz);
void bsp_display_brightness_init(void);
void bsp_display_set_brightness(uint8_t brightness);
uint8_t bsp_display_get_brightness(void);
/* the next refresh is a full one (clears ghosting, flashes) */
void bsp_display_full_refresh(void);
