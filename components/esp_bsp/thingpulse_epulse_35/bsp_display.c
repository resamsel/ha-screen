#include "bsp_display.h"
#include "sdkconfig.h"
#include "bsp_spi.h"
#include "driver/ledc.h"
#include "esp_lcd_ili9488.h"
#include "esp_log.h"
#include "esp_lcd_panel_interface.h"

static const char *TAG = "bsp_display";
static uint8_t g_brightness;

#define BL_MODE    LEDC_LOW_SPEED_MODE
#define BL_TIMER   LEDC_TIMER_0
#define BL_CHANNEL LEDC_CHANNEL_0
#define BL_RES     LEDC_TIMER_10_BIT
#define BL_MAX     1024

/* LVGL renders byte-swapped RGB565 (CONFIG_LV_COLOR_16_SWAP, which the images in main/ are made
 * for); the ILI9488 driver converts native RGB565. Swap back in place just before it converts:
 * LVGL redraws the whole area into the buffer before its next flush. */
static esp_err_t (*s_draw_bitmap)(esp_lcd_panel_t *, int, int, int, int, const void *);

static esp_err_t draw_bitmap_unswap(esp_lcd_panel_t *panel, int x1, int y1, int x2, int y2, const void *data)
{
#if CONFIG_LV_COLOR_16_SWAP
    uint16_t *px = (uint16_t *)data;
    for (size_t i = 0, n = (size_t)(x2 - x1) * (y2 - y1); i < n; i++) px[i] = (uint16_t)((px[i] >> 8) | (px[i] << 8));
#endif
    return s_draw_bitmap(panel, x1, y1, x2, y2, data);
}

void bsp_display_init(esp_lcd_panel_io_handle_t *io_handle, esp_lcd_panel_handle_t *panel_handle, size_t max_transfer_sz)
{
    ESP_LOGI(TAG, "ILI9488 init");
    esp_lcd_panel_io_spi_config_t io_config = {
        .cs_gpio_num = BSP_PIN_LCD_CS,
        .dc_gpio_num = BSP_PIN_LCD_DC,
        .spi_mode = 0,
        .pclk_hz = BSP_LCD_PIXEL_CLOCK_HZ,
        .trans_queue_depth = 10,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)BSP_SPI_HOST, &io_config, io_handle));
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = BSP_PIN_LCD_RST,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR,
        .bits_per_pixel = 18,   /* SPI: 18-bit only; the driver converts RGB565 */
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9488(*io_handle, &panel_config, max_transfer_sz, panel_handle));
    s_draw_bitmap = (*panel_handle)->draw_bitmap;
    (*panel_handle)->draw_bitmap = draw_bitmap_unswap;
    ESP_ERROR_CHECK(esp_lcd_panel_reset(*panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(*panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(*panel_handle, false, false));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(*panel_handle, true));
}

void bsp_display_brightness_init(void)
{
    ledc_timer_config_t t = {
        .speed_mode = BL_MODE, .timer_num = BL_TIMER, .duty_resolution = BL_RES,
        .freq_hz = 5000, .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&t));
    ledc_channel_config_t c = {
        .speed_mode = BL_MODE, .channel = BL_CHANNEL, .timer_sel = BL_TIMER,
        .intr_type = LEDC_INTR_DISABLE, .gpio_num = BSP_PIN_LCD_BL, .duty = 0, .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&c));
}

void bsp_display_set_brightness(uint8_t brightness)
{
    if (brightness > 100) brightness = 100;
    g_brightness = brightness;
    ESP_ERROR_CHECK(ledc_set_duty(BL_MODE, BL_CHANNEL, brightness * (BL_MAX - 1) / 100));
    ESP_ERROR_CHECK(ledc_update_duty(BL_MODE, BL_CHANNEL));
    ESP_LOGI(TAG, "LCD brightness set to %d%%", brightness);
}

uint8_t bsp_display_get_brightness(void) { return g_brightness; }
