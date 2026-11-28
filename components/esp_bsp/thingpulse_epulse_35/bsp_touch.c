#include "bsp_touch.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_ft5x06.h"
#include "esp_log.h"

/* FT6236, polled: the wing wires neither INT nor RST. rotation: LVGL turns the touch points itself,
 * so only the panel's own orientation is set here. */
void bsp_touch_init(esp_lcd_touch_handle_t *touch_handle, i2c_master_bus_handle_t bus_handle, uint16_t xmax, uint16_t ymax, uint16_t rotation)
{
    (void)rotation;
    esp_lcd_panel_io_handle_t io = NULL;
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG();
    io_cfg.scl_speed_hz = 400000;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(bus_handle, &io_cfg, &io));
    esp_lcd_touch_config_t tp_cfg = {
        .x_max = xmax < ymax ? xmax : ymax,
        .y_max = xmax < ymax ? ymax : xmax,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = GPIO_NUM_NC,
        .flags = { .swap_xy = BSP_TOUCH_SWAP_XY, .mirror_x = BSP_TOUCH_MIRROR_X, .mirror_y = BSP_TOUCH_MIRROR_Y },
    };
    esp_err_t err = esp_lcd_touch_new_i2c_ft5x06(io, &tp_cfg, touch_handle);
    if (err != ESP_OK) ESP_LOGE("bsp_touch", "FT6236 not found (%s)", esp_err_to_name(err));
}
