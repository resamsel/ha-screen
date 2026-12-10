#include "bsp_touch.h"

void bsp_touch_init(esp_lcd_touch_handle_t *touch_handle, i2c_master_bus_handle_t bus_handle, uint16_t xmax, uint16_t ymax, uint16_t rotation)
{
    (void)bus_handle; (void)xmax; (void)ymax; (void)rotation;
    *touch_handle = NULL;
}
