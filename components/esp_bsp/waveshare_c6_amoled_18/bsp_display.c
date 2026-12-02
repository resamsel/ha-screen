#include "bsp_display.h"
#include <stdlib.h>
#include <string.h>
#include "bsp_i2c.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_sh8601.h"
#include "esp_log.h"

static const char *TAG = "bsp_display";

/* V1: SH8601 (Waveshare's init) */
static const sh8601_lcd_init_cmd_t sh8601_init[] = {
    {0x11, (uint8_t[]){0x00}, 0, 120},
    {0x44, (uint8_t[]){0x01, 0xD1}, 2, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 10},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0x6F}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xBF}, 4, 0},
    {0x51, (uint8_t[]){0x00}, 1, 10},
    {0x29, (uint8_t[]){0x00}, 0, 10},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
};

/* V2: CO5300, same QSPI protocol, so the SH8601 driver sends its init (Waveshare's) */
static const sh8601_lcd_init_cmd_t co5300_init[] = {
    {0xFE, (uint8_t[]){0x00}, 1, 0},
    {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x51, (uint8_t[]){0xFF}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},
    {0x2A, (uint8_t[]){0x00, 0x00, 0x01, 0x6F}, 4, 0},
    {0x2B, (uint8_t[]){0x00, 0x00, 0x01, 0xBF}, 4, 0},
    {0x11, (uint8_t[]){0x00}, 0, 100},
    {0x29, (uint8_t[]){0x00}, 0, 0},
};

/* ---- Turning panel --------------------------------------------------------------------------
 * Neither controller can swap x and y over QSPI, and LVGL 8's own software rotation flushes
 * stripes of odd heights, which these panels (even areas only) garble. So this panel handle
 * wraps the real one: esp_lvgl_port sets swap_xy/mirror on it for each rotation (as on a panel
 * that rotates in hardware), and draw_bitmap copies each area turned into a DMA buffer. LVGL's
 * areas are rounded to even pixels (main.c), so the turned areas are even too. */
typedef struct {
    esp_lcd_panel_t base;
    esp_lcd_panel_handle_t panel;   /* the SH8601/CO5300 */
    bool swap, mx, my;
    uint16_t *buf;                  /* turned pixels; free again once the previous flush is done */
    size_t buf_px;
} turn_panel_t;

static esp_err_t turn_reset(esp_lcd_panel_t *p) { return esp_lcd_panel_reset(((turn_panel_t *)p)->panel); }
static esp_err_t turn_init(esp_lcd_panel_t *p) { return esp_lcd_panel_init(((turn_panel_t *)p)->panel); }
static esp_err_t turn_del(esp_lcd_panel_t *p)
{
    turn_panel_t *t = (turn_panel_t *)p;
    esp_lcd_panel_del(t->panel);
    free(t->buf);
    free(t);
    return ESP_OK;
}
static esp_err_t turn_mirror(esp_lcd_panel_t *p, bool x, bool y) { turn_panel_t *t = (turn_panel_t *)p; t->mx = x; t->my = y; return ESP_OK; }
static esp_err_t turn_swap_xy(esp_lcd_panel_t *p, bool s) { ((turn_panel_t *)p)->swap = s; return ESP_OK; }
static esp_err_t turn_set_gap(esp_lcd_panel_t *p, int x, int y) { (void)p; (void)x; (void)y; return ESP_OK; }   /* fixed: bsp_display_init */
static esp_err_t turn_invert(esp_lcd_panel_t *p, bool inv) { return esp_lcd_panel_invert_color(((turn_panel_t *)p)->panel, inv); }
static esp_err_t turn_on_off(esp_lcd_panel_t *p, bool on) { return esp_lcd_panel_disp_on_off(((turn_panel_t *)p)->panel, on); }
static esp_err_t turn_sleep(esp_lcd_panel_t *p, bool s) { return esp_lcd_panel_disp_sleep(((turn_panel_t *)p)->panel, s); }

/* logical (LVGL) area -> native panel area: swap x/y first, then mirror within the panel */
static esp_err_t turn_draw(esp_lcd_panel_t *p, int x1, int y1, int x2, int y2, const void *data)
{
    turn_panel_t *t = (turn_panel_t *)p;
    if (!t->swap && !t->mx && !t->my) return esp_lcd_panel_draw_bitmap(t->panel, x1, y1, x2, y2, data);
    const int w = x2 - x1, h = y2 - y1;
    const int pw = t->swap ? h : w, ph = t->swap ? w : h;
    if ((size_t)(w * h) > t->buf_px) return ESP_ERR_INVALID_SIZE;
    int px = t->swap ? y1 : x1, py = t->swap ? x1 : y1;
    if (t->mx) px = BSP_H_RES - (px + pw);
    if (t->my) py = BSP_V_RES - (py + ph);
    const uint16_t *src = data;
    uint16_t *dst = t->buf;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            int u = t->swap ? j : i, v = t->swap ? i : j;
            if (t->mx) u = pw - 1 - u;
            if (t->my) v = ph - 1 - v;
            dst[v * pw + u] = src[j * w + i];
        }
    }
    return esp_lcd_panel_draw_bitmap(t->panel, px, py, px + pw, py + ph, dst);
}

static esp_lcd_panel_io_handle_t s_io;
static uint8_t s_brightness = 100;

void bsp_display_init(esp_lcd_panel_io_handle_t *io_handle, esp_lcd_panel_handle_t *panel_handle, size_t max_transfer_sz)
{
    const bool v1 = bsp_variant() == BSP_VARIANT_V1_SH8601;
    const spi_bus_config_t bus = SH8601_PANEL_BUS_QSPI_CONFIG(BSP_PIN_LCD_PCLK, BSP_PIN_LCD_D0, BSP_PIN_LCD_D1,
                                                              BSP_PIN_LCD_D2, BSP_PIN_LCD_D3, max_transfer_sz * 2);
    ESP_ERROR_CHECK(spi_bus_initialize(BSP_LCD_SPI_HOST, &bus, SPI_DMA_CH_AUTO));
    const esp_lcd_panel_io_spi_config_t io_cfg = SH8601_PANEL_IO_QSPI_CONFIG(BSP_PIN_LCD_CS, NULL, NULL);
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)BSP_LCD_SPI_HOST, &io_cfg, io_handle));
    s_io = *io_handle;

    sh8601_vendor_config_t vendor = {
        .init_cmds = v1 ? sh8601_init : co5300_init,
        .init_cmds_size = v1 ? sizeof(sh8601_init) / sizeof(sh8601_init[0]) : sizeof(co5300_init) / sizeof(co5300_init[0]),
        .flags = { .use_qspi_interface = 1 },
    };
    const esp_lcd_panel_dev_config_t panel_cfg = {
        .reset_gpio_num = GPIO_NUM_NC,   /* reset by bsp_i2c_init (IO expander) */
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
        .vendor_config = &vendor,
    };
    esp_lcd_panel_handle_t panel;
    ESP_ERROR_CHECK(esp_lcd_new_panel_sh8601(*io_handle, &panel_cfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    if (!v1) ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, BSP_CO5300_X_GAP, 0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));

    turn_panel_t *t = calloc(1, sizeof *t);
    assert(t);
    t->panel = panel;
    t->buf_px = max_transfer_sz;
    /* up front: a flush that fails leaves LVGL waiting for it forever */
    t->buf = heap_caps_malloc(max_transfer_sz * sizeof(uint16_t), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(t->buf);
    t->base = (esp_lcd_panel_t){
        .reset = turn_reset, .init = turn_init, .del = turn_del, .draw_bitmap = turn_draw,
        .mirror = turn_mirror, .swap_xy = turn_swap_xy, .set_gap = turn_set_gap,
        .invert_color = turn_invert, .disp_on_off = turn_on_off, .disp_sleep = turn_sleep,
    };
    *panel_handle = &t->base;
    ESP_LOGI(TAG, "%s panel %dx%d", v1 ? "SH8601" : "CO5300", BSP_H_RES, BSP_V_RES);
}

void bsp_display_brightness_init(void) {}

/* AMOLED: no backlight, the controller dims the pixels (0x51); 0-100 % */
void bsp_display_set_brightness(uint8_t brightness)
{
    if (brightness > 100) brightness = 100;
    s_brightness = brightness;
    uint8_t v = (uint8_t)(brightness * 255 / 100);
    esp_lcd_panel_io_tx_param(s_io, (0x02 << 24) | (0x51 << 8), &v, 1);
}

uint8_t bsp_display_get_brightness(void) { return s_brightness; }
