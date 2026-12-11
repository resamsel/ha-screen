/* 1.54" 200x200 black/white e-paper (SSD1681-class) behind the esp_lcd panel interface, so
 * esp_lvgl_port drives it like the LCDs.
 *
 * LVGL renders RGB565; draw_bitmap thresholds each pixel into a 1-bit frame buffer and reports
 * the flush done at once. A refresh task waits until the drawing has been quiet for
 * EPD_SETTLE_MS, then sends the frame with a partial refresh (no flashing, ~0.3 s); every
 * EPD_FULL_EVERY partial refreshes, or when asked, a full refresh clears the ghosting.
 * Init and waveforms follow Waveshare's V2 example (02_Example/ESP-IDF/V2). */
#include <string.h>
#include "bsp_display.h"
#include "bsp_spi.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io_interface.h"
#include "esp_heap_caps.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

static const char *TAG = "bsp_epd";

#define EPD_W           BSP_H_RES
#define EPD_H           BSP_V_RES
#define EPD_ROW_BYTES   (EPD_W / 8)
#define EPD_FB_BYTES    (EPD_ROW_BYTES * EPD_H)
#define EPD_SETTLE_MS   150     /* refresh once LVGL has stopped drawing this long */
#define EPD_MAX_WAIT_MS 1000    /* ...but at the latest this long after the first change (spinners) */
#define EPD_FULL_EVERY  30      /* partial refreshes between two full ones (ghosting) */
#define EPD_BLACK_BELOW 200     /* luminance under this is black: only near-white stays white,
                                 * so grey text and accent colours show */

static const uint8_t s_lut_full[159] = {
    0x80, 0x48, 0x40, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x40, 0x48, 0x80, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x80, 0x48, 0x40, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x40, 0x48, 0x80, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0xA, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x8, 0x1, 0x0, 0x8, 0x1, 0x0, 0x2,
    0xA, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x0, 0x0, 0x0,
    0x22, 0x17, 0x41, 0x0, 0x32, 0x20,
};

static const uint8_t s_lut_partial[159] = {
    0x0, 0x40, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x80, 0x80, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x40, 0x40, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x80, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0xF, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x1, 0x1, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x0, 0x0, 0x0,
    0x02, 0x17, 0x41, 0xB0, 0x32, 0x28,
};

static spi_device_handle_t s_spi;
static uint8_t s_fb[EPD_FB_BYTES];        /* what LVGL drew; bit set = white */
static uint8_t *s_tx;                     /* DMA copy of s_fb being sent */
static portMUX_TYPE s_fb_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_task;
static volatile bool s_full_req = true;   /* the first frame is a full refresh */
static uint8_t s_brightness = 100;

/* ---- low-level SPI (CS and DC by hand, as the panel wants a command byte per transfer) ---- */

static void epd_tx(const uint8_t *data, size_t len, bool is_data)
{
    gpio_set_level(BSP_PIN_EPD_DC, is_data);
    gpio_set_level(BSP_PIN_EPD_CS, 0);
    spi_transaction_t t = { .length = len * 8, .tx_buffer = data };
    ESP_ERROR_CHECK(spi_device_polling_transmit(s_spi, &t));
    gpio_set_level(BSP_PIN_EPD_CS, 1);
}

static void epd_cmd(uint8_t c) { epd_tx(&c, 1, false); }
static void epd_data(uint8_t d) { epd_tx(&d, 1, true); }

static void epd_wait(void)
{
    int64_t n = 0;
    while (gpio_get_level(BSP_PIN_EPD_BUSY) == 1) {
        vTaskDelay(pdMS_TO_TICKS(5));
        if (++n == 1000) ESP_LOGW(TAG, "panel busy for 5 s");
    }
}

static void epd_reset(void)
{
    gpio_set_level(BSP_PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(BSP_PIN_EPD_RST, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(BSP_PIN_EPD_RST, 1);
    vTaskDelay(pdMS_TO_TICKS(50));
    epd_wait();
}

static void epd_set_lut(const uint8_t *lut)
{
    epd_cmd(0x32);
    epd_tx(lut, 153, true);
    epd_wait();
    epd_cmd(0x3f); epd_data(lut[153]);
    epd_cmd(0x03); epd_data(lut[154]);
    epd_cmd(0x04); epd_data(lut[155]); epd_data(lut[156]); epd_data(lut[157]);
    epd_cmd(0x2c); epd_data(lut[158]);
}

/* RAM window: x 0..W-1, y counting down from H-1 (data entry mode 0x01), as Waveshare's */
static void epd_window(void)
{
    epd_cmd(0x44); epd_data(0); epd_data((EPD_W - 1) >> 3);
    epd_cmd(0x45); epd_data((EPD_H - 1) & 0xff); epd_data((EPD_H - 1) >> 8); epd_data(0); epd_data(0);
}

static void epd_cursor(void)
{
    epd_cmd(0x4E); epd_data(0);
    epd_cmd(0x4F); epd_data((EPD_H - 1) & 0xff); epd_data((EPD_H - 1) >> 8);
}

static void epd_write_ram(uint8_t reg, const uint8_t *buf)
{
    epd_cursor();
    epd_cmd(reg);
    epd_tx(buf, EPD_FB_BYTES, true);
}

static void epd_init_full(void)
{
    epd_reset();
    epd_cmd(0x12);                       /* software reset */
    epd_wait();
    epd_cmd(0x01); epd_data(0xC7); epd_data(0x00); epd_data(0x01);   /* 200 gates */
    epd_cmd(0x11); epd_data(0x01);       /* data entry: x+, y- */
    epd_window();
    epd_cmd(0x3C); epd_data(0x01);       /* border */
    epd_cmd(0x18); epd_data(0x80);       /* internal temperature sensor */
    epd_cmd(0x22); epd_data(0xB1);       /* load temperature and waveform */
    epd_cmd(0x20);
    epd_cursor();
    epd_wait();
    epd_set_lut(s_lut_full);
}

static void epd_init_partial(void)
{
    epd_reset();
    epd_set_lut(s_lut_partial);
    epd_cmd(0x37);
    static const uint8_t opt[10] = { 0, 0, 0, 0, 0, 0x40, 0, 0, 0, 0 };
    epd_tx(opt, sizeof opt, true);
    epd_cmd(0x3C); epd_data(0x80);
    epd_cmd(0x22); epd_data(0xC0);
    epd_cmd(0x20);
    epd_wait();
    epd_window();
}

/* full refresh: both RAMs get the frame, so the next partial refresh diffs against it */
static void epd_show_full(const uint8_t *buf)
{
    epd_init_full();
    epd_write_ram(0x24, buf);
    epd_write_ram(0x26, buf);
    epd_cmd(0x22); epd_data(0xC7);
    epd_cmd(0x20);
    epd_wait();
    epd_init_partial();
}

static void epd_show_partial(const uint8_t *buf)
{
    epd_write_ram(0x24, buf);
    epd_cmd(0x22); epd_data(0xCF);
    epd_cmd(0x20);
    epd_wait();
}

static void epd_task(void *arg)
{
    int partials = 0;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        const TickType_t start = xTaskGetTickCount();
        while (xTaskGetTickCount() - start < pdMS_TO_TICKS(EPD_MAX_WAIT_MS) &&
               ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(EPD_SETTLE_MS))) { }   /* until quiet */
        taskENTER_CRITICAL(&s_fb_lock);
        const bool same = memcmp(s_tx, s_fb, EPD_FB_BYTES) == 0;
        if (!same) memcpy(s_tx, s_fb, EPD_FB_BYTES);
        taskEXIT_CRITICAL(&s_fb_lock);
        if (same && !s_full_req) continue;   /* only colours that map to the same pixels changed */
        ESP_LOGD(TAG, "refresh (%s)", s_full_req ? "full" : "partial");
        if (s_full_req || ++partials >= EPD_FULL_EVERY) {
            s_full_req = false;
            partials = 0;
            epd_show_full(s_tx);
        } else {
            epd_show_partial(s_tx);
        }
        ESP_LOGD(TAG, "refresh done");
    }
}

void bsp_display_full_refresh(void)
{
    s_full_req = true;
    if (s_task) xTaskNotifyGive(s_task);
}

/* ---- esp_lcd panel IO: only carries esp_lvgl_port's "transfer done" callback ---- */

typedef struct {
    esp_lcd_panel_io_t base;
    esp_lcd_panel_io_color_trans_done_cb_t done_cb;
    void *done_ctx;
} epd_io_t;

static epd_io_t s_io;

static esp_err_t io_tx_param(esp_lcd_panel_io_t *io, int cmd, const void *p, size_t n) { return ESP_OK; }
static esp_err_t io_rx_param(esp_lcd_panel_io_t *io, int cmd, void *p, size_t n) { return ESP_ERR_NOT_SUPPORTED; }
static esp_err_t io_tx_color(esp_lcd_panel_io_t *io, int cmd, const void *c, size_t n) { return ESP_OK; }
static esp_err_t io_del(esp_lcd_panel_io_t *io) { return ESP_OK; }
static esp_err_t io_register_cbs(esp_lcd_panel_io_t *io, const esp_lcd_panel_io_callbacks_t *cbs, void *ctx)
{
    epd_io_t *e = __containerof(io, epd_io_t, base);
    e->done_cb = cbs->on_color_trans_done;
    e->done_ctx = ctx;
    return ESP_OK;
}

/* ---- esp_lcd panel ---- */

static esp_lcd_panel_t s_panel;

static esp_err_t p_reset(esp_lcd_panel_t *p) { return ESP_OK; }
static esp_err_t p_init(esp_lcd_panel_t *p) { return ESP_OK; }
static esp_err_t p_mirror(esp_lcd_panel_t *p, bool x, bool y) { return ESP_OK; }
static esp_err_t p_swap_xy(esp_lcd_panel_t *p, bool s) { return ESP_OK; }
static esp_err_t p_set_gap(esp_lcd_panel_t *p, int x, int y) { return ESP_OK; }
static esp_err_t p_invert(esp_lcd_panel_t *p, bool i) { return ESP_OK; }
static esp_err_t p_on_off(esp_lcd_panel_t *p, bool on) { return ESP_OK; }
static esp_err_t p_del(esp_lcd_panel_t *p) { return ESP_OK; }

static inline bool px_white(uint16_t v)
{
#if CONFIG_LV_COLOR_16_SWAP
    v = (uint16_t)((v << 8) | (v >> 8));
#endif
    unsigned r = (v >> 11) << 3, g = ((v >> 5) & 0x3f) << 2, b = (v & 0x1f) << 3;
    return ((r * 77 + g * 150 + b * 29) >> 8) >= EPD_BLACK_BELOW;
}

/* x_end, y_end exclusive */
static esp_err_t p_draw_bitmap(esp_lcd_panel_t *p, int x1, int y1, int x2, int y2, const void *color)
{
    const uint16_t *src = color;
    if (x1 < 0) x1 = 0;
    if (y1 < 0) y1 = 0;
    const int w = x2 - x1;
    taskENTER_CRITICAL(&s_fb_lock);
    for (int y = y1; y < y2 && y < EPD_H; y++) {
        const uint16_t *row = src + (y - y1) * w;
        uint8_t *dst = s_fb + y * EPD_ROW_BYTES;
        for (int x = x1; x < x2 && x < EPD_W; x++) {
            const uint8_t bit = 0x80 >> (x & 7);
            if (px_white(row[x - x1])) dst[x >> 3] |= bit;
            else dst[x >> 3] &= ~bit;
        }
    }
    taskEXIT_CRITICAL(&s_fb_lock);
    if (s_task) xTaskNotifyGive(s_task);
    if (s_io.done_cb) s_io.done_cb(&s_io.base, NULL, s_io.done_ctx);   /* flush done: LVGL goes on */
    return ESP_OK;
}

void bsp_display_init(esp_lcd_panel_io_handle_t *io_handle, esp_lcd_panel_handle_t *panel_handle, size_t max_transfer_sz)
{
    (void)max_transfer_sz;
    /* keep the board on from battery, audio off, panel on */
    gpio_config_t out = {
        .pin_bit_mask = (1ULL << BSP_PIN_VBAT_PWR) | (1ULL << BSP_PIN_AUDIO_PWR) | (1ULL << BSP_PIN_EPD_PWR) |
                        (1ULL << BSP_PIN_EPD_CS) | (1ULL << BSP_PIN_EPD_DC) | (1ULL << BSP_PIN_EPD_RST),
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_hold_dis(BSP_PIN_VBAT_PWR);   /* held low through a power-off deep sleep (bsp_power_off) */
    gpio_hold_dis(BSP_PIN_EPD_PWR);
    ESP_ERROR_CHECK(gpio_config(&out));
    gpio_set_level(BSP_PIN_VBAT_PWR, 1);
    gpio_set_level(BSP_PIN_AUDIO_PWR, 1);
    gpio_set_level(BSP_PIN_EPD_PWR, 0);
    gpio_set_level(BSP_PIN_EPD_CS, 1);
    gpio_config_t in = { .pin_bit_mask = 1ULL << BSP_PIN_EPD_BUSY, .mode = GPIO_MODE_INPUT };
    ESP_ERROR_CHECK(gpio_config(&in));
    vTaskDelay(pdMS_TO_TICKS(10));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 20 * 1000 * 1000,
        .mode = 0,
        .spics_io_num = -1,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(BSP_SPI_HOST, &dev, &s_spi));
    s_tx = heap_caps_malloc(EPD_FB_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    assert(s_tx);
    memset(s_fb, 0xff, sizeof s_fb);

    s_io.base = (esp_lcd_panel_io_t){
        .rx_param = io_rx_param, .tx_param = io_tx_param, .tx_color = io_tx_color,
        .del = io_del, .register_event_callbacks = io_register_cbs,
    };
    s_panel = (esp_lcd_panel_t){
        .reset = p_reset, .init = p_init, .draw_bitmap = p_draw_bitmap, .mirror = p_mirror,
        .swap_xy = p_swap_xy, .set_gap = p_set_gap, .invert_color = p_invert,
        .disp_on_off = p_on_off, .del = p_del,
    };
    *io_handle = &s_io.base;
    *panel_handle = &s_panel;
    xTaskCreate(epd_task, "epd", 3072, NULL, 3, &s_task);
    ESP_LOGI(TAG, "e-paper %dx%d ready", EPD_W, EPD_H);
}

/* e-paper has no backlight: the value is only kept so the UI reads back what it set */
void bsp_display_brightness_init(void) {}
void bsp_display_set_brightness(uint8_t brightness) { s_brightness = brightness > 100 ? 100 : brightness; }
uint8_t bsp_display_get_brightness(void) { return s_brightness; }
