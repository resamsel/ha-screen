#include "bsp_touch.h"
#include "bsp_i2c.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_touch_cst816s.h"
#include "esp_lcd_touch_ft5x06.h"
#include "esp_log.h"

static const char *TAG = "bsp_touch";

/* CST820 (V2, CST816S protocol) or FT3168 (V1, FT5x06 protocol); both report native portrait
 * coordinates, LVGL turns them with the display. Reset is done by bsp_i2c_init. */
void bsp_touch_init(esp_lcd_touch_handle_t *touch_handle, i2c_master_bus_handle_t bus_handle, uint16_t xmax, uint16_t ymax, uint16_t rotation)
{
    (void)rotation;
    esp_lcd_touch_config_t tp_cfg = {
        .x_max = xmax,
        .y_max = ymax,
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = BSP_PIN_TP_INT,
    };
    bool v1 = bsp_variant() == BSP_VARIANT_V1_SH8601;
    esp_lcd_panel_io_i2c_config_t io_cfg = v1 ? (esp_lcd_panel_io_i2c_config_t)ESP_LCD_TOUCH_IO_I2C_FT5x06_CONFIG()
                                              : (esp_lcd_panel_io_i2c_config_t)ESP_LCD_TOUCH_IO_I2C_CST816S_CONFIG();
    io_cfg.scl_speed_hz = 400000;
    esp_lcd_panel_io_handle_t io = NULL;
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(bus_handle, &io_cfg, &io));
    esp_err_t err = v1 ? esp_lcd_touch_new_i2c_ft5x06(io, &tp_cfg, touch_handle)
                       : esp_lcd_touch_new_i2c_cst816s(io, &tp_cfg, touch_handle);
    if (err != ESP_OK) ESP_LOGE(TAG, "touch init failed: %s", esp_err_to_name(err));
}
