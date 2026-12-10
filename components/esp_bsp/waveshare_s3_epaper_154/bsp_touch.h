#pragma once
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_lcd_touch.h"
#include "bsp_board.h"
/* no touch panel on this board: leaves *touch_handle NULL */
void bsp_touch_init(esp_lcd_touch_handle_t *touch_handle, i2c_master_bus_handle_t bus_handle, uint16_t xmax, uint16_t ymax, uint16_t rotation);
