/* Screenshots over the USB cable: send "s" to the board's USB serial port and it redraws the
 * whole screen once, writing every flushed area as text lines:
 *   SHOT <w> <h>                start
 *   AREA <x1> <y1> <x2> <y2>    followed by one hex line per row (RGB565 as LVGL stores it)
 *   SHOT END
 * tools/screenshot.py turns that into a PNG. There is no full frame buffer in RAM. */
#include "screenshot.h"
#include "sdkconfig.h"
#include <stdio.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#if CONFIG_SOC_USB_SERIAL_JTAG_SUPPORTED
#include "driver/usb_serial_jtag.h"
#define port_write(t, n) usb_serial_jtag_write_bytes(t, n, portMAX_DELAY)
#define port_read(c, ticks) usb_serial_jtag_read_bytes(c, 1, ticks)
#else
/* ESP32: the console UART (CONFIG_ESP_CONSOLE_UART_BAUDRATE, 1000000 on the ThingPulse);
 * logging is off while a shot is sent so no log line cuts into the hex rows */
#include "driver/uart.h"
#define port_write(t, n) uart_write_bytes(UART_NUM_0, t, n)
#define port_read(c, ticks) uart_read_bytes(UART_NUM_0, c, 1, ticks)
#endif
#include "esp_lvgl_port.h"
#include "esp_log.h"

/* straight to the USB driver: the console path is too slow for ~220 KB of hex */
static void out(const char *t, int n) { port_write(t, n); }

static void (*s_flush)(lv_disp_drv_t *, const lv_area_t *, lv_color_t *);

static void dump_flush(lv_disp_drv_t *drv, const lv_area_t *a, lv_color_t *px)
{
    static char line[480 * 4 + 2];   /* widest screen: the ThingPulse in landscape */
    static const char hex[] = "0123456789abcdef";
    int w = lv_area_get_width(a);
    char hdr[48];
    out(hdr, snprintf(hdr, sizeof(hdr), "AREA %d %d %d %d\n", a->x1, a->y1, a->x2, a->y2));
    const uint8_t *p = (const uint8_t *)px;
    for (int y = a->y1; y <= a->y2; y++) {
        int k = 0;
        for (int x = 0; x < w * 2; x++, p++) { line[k++] = hex[*p >> 4]; line[k++] = hex[*p & 15]; }
        line[k++] = '\n';
        out(line, k);
    }
    s_flush(drv, a, px);
}

static void (*s_touch)(void);
static void (*s_page)(int);
static void (*s_tap)(int, int);
void screenshot_set_tap_cb(void (*cb)(int, int)) { s_tap = cb; }
static void (*s_view)(int);
static void (*s_cfg)(int);
void screenshot_set_cfg_cb(void (*cb)(int)) { s_cfg = cb; }
void screenshot_set_view_cb(void (*cb)(int)) { s_view = cb; }
static void (*s_rot)(int);
void screenshot_set_rot_cb(void (*cb)(int)) { s_rot = cb; }
static void (*s_theme)(int);
void screenshot_set_theme_cb(void (*cb)(int)) { s_theme = cb; }
void screenshot_set_page_cb(void (*cb)(int)) { s_page = cb; }
void screenshot_set_touch_cb(void (*cb)(void)) { s_touch = cb; }

static void take(bool touch)
{
    if (touch && s_touch && lvgl_port_lock(0)) {
        s_touch();
        lvgl_port_unlock();
        vTaskDelay(pdMS_TO_TICKS(400));   /* let the fade-in finish */
    }
    if (!lvgl_port_lock(0)) return;
    lv_disp_t *d = lv_disp_get_default();
    if (d) {
        s_flush = d->driver->flush_cb;
        d->driver->flush_cb = dump_flush;
#if !CONFIG_SOC_USB_SERIAL_JTAG_SUPPORTED
        esp_log_level_set("*", ESP_LOG_NONE);
#endif
        char hdr[32];
        out(hdr, snprintf(hdr, sizeof(hdr), "SHOT %d %d\n", (int)lv_disp_get_hor_res(d), (int)lv_disp_get_ver_res(d)));
        lv_obj_invalidate(lv_scr_act());
        lv_refr_now(d);
        d->driver->flush_cb = s_flush;
        out("SHOT END\n", 9);
#if !CONFIG_SOC_USB_SERIAL_JTAG_SUPPORTED
        uart_wait_tx_done(UART_NUM_0, pdMS_TO_TICKS(30000));
        esp_log_level_set("*", ESP_LOG_INFO);
#endif
    }
    lvgl_port_unlock();
}

static void task(void *arg)
{
    (void)arg;
    uint8_t c;
    for (;;)
        if (port_read(&c, portMAX_DELAY) != 1) continue;
        else if (c == 's' || c == 'S') take(c == 'S');
        else if (c >= '0' && c <= '9') {   /* page 0..9, or two digits sent together (10, 11, ...) */
            int pg = c - '0';
            uint8_t d;
            if (port_read(&d, pdMS_TO_TICKS(100)) == 1 && d >= '0' && d <= '9') pg = pg * 10 + d - '0';
            if (s_page && lvgl_port_lock(0)) { s_page(pg); lvgl_port_unlock(); }
        }
        else if (c == 'V') {              /* V<n>: show dashboard view n (0 = first) */
            if (port_read(&c, pdMS_TO_TICKS(500)) == 1 && c >= '0' && c <= '9'
                && s_view && lvgl_port_lock(0)) { s_view(c - '0'); lvgl_port_unlock(); }
        }
        else if (c == 'R') {              /* R<n>: turn to rotation n (0..3) */
            if (port_read(&c, pdMS_TO_TICKS(500)) == 1 && c >= '0' && c <= '3'
                && s_rot && lvgl_port_lock(0)) { s_rot(c - '0'); lvgl_port_unlock(); }
        }
        else if (c == 'M') {              /* M<0|1>: dark / light theme */
            if (port_read(&c, pdMS_TO_TICKS(500)) == 1 && (c == '0' || c == '1')
                && s_theme && lvgl_port_lock(0)) { s_theme(c - '0'); lvgl_port_unlock(); }
        }
        else if (c == 'C') {              /* C<n>: open config panel page n; C9 closes it */
            if (port_read(&c, pdMS_TO_TICKS(500)) == 1 && c >= '0' && c <= '9'
                && s_cfg && lvgl_port_lock(0)) { s_cfg(c - '0'); lvgl_port_unlock(); }
        }
        else if (c == 'T') {
            char buf[16];
            int n = 0;
            while (n < (int)sizeof(buf) - 1 && port_read(&c, pdMS_TO_TICKS(500)) == 1 && c != '\n') buf[n++] = c;
            buf[n] = 0;
            int x, y;
            if (s_tap && sscanf(buf, "%d,%d", &x, &y) == 2 && lvgl_port_lock(0)) { s_tap(x, y); lvgl_port_unlock(); }
        }
}

void screenshot_start(void)
{
#if CONFIG_SOC_USB_SERIAL_JTAG_SUPPORTED
    usb_serial_jtag_driver_config_t cfg = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.tx_buffer_size = 2048;
    if (usb_serial_jtag_driver_install(&cfg) != ESP_OK) return;
#else
    if (uart_driver_install(UART_NUM_0, 256, 4096, 0, NULL, 0) != ESP_OK) return;
#endif
    xTaskCreate(task, "shot", 3072, NULL, 2, NULL);
}
