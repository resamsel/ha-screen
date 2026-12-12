#include "screenshot.h"
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <time.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_check.h"

#include "nvs_flash.h"

#include "esp_lvgl_port.h"
#if CONFIG_PM_ENABLE
#include "esp_pm.h"
#include "esp_sleep.h"
#endif

#include "bsp_display.h"
#include "bsp_touch.h"
#include "screen.h"
#include "bsp_i2c.h"
#include "bsp_spi.h"
#include "ha_client.h"
#include "esphome_api.h"
#include "provision.h"
#include "icons.h"
#include "touchfx.h"
#include "wx_layout.h"
#include "ota.h"
#include "esp_timer.h"

#include "bsp_board.h"
#ifndef BSP_EPAPER
#define BSP_EPAPER 0
#endif
#if BSP_EPAPER
/* e-paper: every refresh costs ~0.3 s and flickers, so animations jump to their end value */
#define lv_anim_set_time(a, t)          lv_anim_set_time((a), 0)
#define lv_anim_set_playback_time(a, t) lv_anim_set_playback_time((a), 0)
#define lv_anim_set_repeat_count(a, n)  lv_anim_set_repeat_count((a), 0)
#endif
#define BUTTON_GPIO BSP_BUTTON_GPIO   /* BOOT button, low when pressed */
#include "driver/gpio.h"
static void button_init(void);
#include "config.h"
// #include "bsp_wifi.h"
// #include "bsp_sdcard.h"
#ifndef BSP_HAS_POWER_OFF
#define BSP_HAS_POWER_OFF 0
#endif
#if BSP_HAS_POWER_OFF
#include "bsp_battery.h"   /* bsp_power_off */
#endif
#if BSP_HAS_IMU
#include "bsp_qmi8658.h"
#endif
#include "imu.h"

// #include "iot_button.h"
// #include "button_gpio.h"

#include "demos/lv_demos.h"

/* Montserrat with umlauts etc. (tools/make_fonts.py); symbols fall back to the built-ins */
LV_FONT_DECLARE(lv_font_latin_12)
LV_FONT_DECLARE(lv_font_latin_14)
LV_FONT_DECLARE(lv_font_latin_16)
LV_FONT_DECLARE(lv_font_emoji_16)   /* the banner: emoji, then lv_font_latin_16 */
LV_FONT_DECLARE(lv_font_latin_20)
LV_FONT_DECLARE(lv_font_latin_22)
LV_FONT_DECLARE(lv_font_latin_28)
LV_FONT_DECLARE(lv_font_latin_36)
LV_FONT_DECLARE(lv_font_clock_24)
LV_FONT_DECLARE(lv_font_clock_28)
LV_FONT_DECLARE(lv_font_clock_32)
LV_FONT_DECLARE(lv_font_clock_36)
LV_FONT_DECLARE(lv_font_clock_40)
LV_FONT_DECLARE(lv_font_clock_44)
LV_FONT_DECLARE(lv_font_clock_48)
LV_FONT_DECLARE(lv_font_clock_56)
LV_FONT_DECLARE(lv_font_clock_64)
LV_FONT_DECLARE(lv_font_clock_72)


// #include "lvgl_ui.h"

#define EXAMPLE_DISPLAY_ROTATION 0

#if EXAMPLE_DISPLAY_ROTATION == 90 || EXAMPLE_DISPLAY_ROTATION == 270
#define EXAMPLE_LCD_H_RES (BSP_V_RES)
#define EXAMPLE_LCD_V_RES (BSP_H_RES)
#else
#define EXAMPLE_LCD_H_RES (BSP_H_RES)
#define EXAMPLE_LCD_V_RES (BSP_V_RES)
#endif

/* the panel's offset in the controller's RAM (Waveshare: 34 px on its short side); none = no call */
#define PANEL_GAP(x, y) do { if (BSP_PANEL_GAP_X || BSP_PANEL_GAP_Y) ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel_handle, (x), (y))); } while (0)

#ifndef BSP_EVEN_AREAS
#define BSP_EVEN_AREAS 0   /* 1: the panel takes only areas that start and end on even pixels */
#endif

#define EXAMPLE_LCD_DRAW_BUFF_HEIGHT (BSP_DRAW_LINES)
#ifndef BSP_DRAW_DOUBLE
#define BSP_DRAW_DOUBLE 1   /* two LVGL draw buffers: render one while the other is sent */
#endif
#define EXAMPLE_LCD_DRAW_BUFF_DOUBLE (BSP_DRAW_DOUBLE)


static char *TAG = "lvgl_example";

/* LCD IO and panel */
static esp_lcd_panel_io_handle_t io_handle = NULL;
static esp_lcd_panel_handle_t panel_handle = NULL;
static esp_lcd_touch_handle_t touch_handle = NULL;

/* LVGL display and touch */
static lv_display_t *lvgl_disp = NULL;
static lv_indev_t *lvgl_touch_indev = NULL;


#if BSP_EVEN_AREAS
/* QSPI AMOLED (AMOLED 1.8): areas widened to even start and end pixels */
static void even_area(lv_area_t *a)
{
    a->x1 &= ~1;
    a->y1 &= ~1;
    a->x2 |= 1;
    a->y2 |= 1;
}
#endif

static esp_err_t app_lvgl_init(void);
static void create_ui(void);
static void theme_set(bool light);
static void set_busy(bool busy);
static void show_status(ha_state_t state);
static void ha_busy(bool busy);
static void ha_button_changed(int page, int row, ha_btn_state_t state, const char *name);
static void ha_button_pressed(int page, int row, bool ok);
static void ha_picture_changed(int page, int row, uint16_t *px, int w, int h, int zoom, const char *name);
static void ha_forecast_changed(int page, int row, const ha_forecast_t *f, int n, bool hourly);
static void ha_calendar_changed(int page, int row, const cal_event_t *ev, int n, uint32_t mask, int64_t month);
static void ha_climate_changed(int page, int row, const ha_climate_t *c, const char *name);
static void ha_light_changed(int page, int row, const char *state, int pct, const char *name);
static void ha_alarm_changed(int page, int row, const char *state, int code, bool arm_code, const char *name);
static void ha_alarm_result(int page, int row, bool ok);
static void alarm_pad_open(int pg, int i, int cmd);
static void ha_todo_changed(int page, int row, const ha_todo_item_t *items, int n);
static void ha_media_changed(int page, int row, const char *state, const char *title, const char *artist, const char *name);
static void ha_weather_changed(int page, int row, const char *cond, const char *temp, const char *unit,
                               const char *hum, const char *name);
static void apply_panel_theme(bool light);
static void ha_sensor_changed(int page, int row, const char *value, const char *unit, const char *name);
static void ha_layout_changed(const ha_layout_t *layout);
static void ha_theme_changed(const ha_theme_t *theme);
static void ha_icon_changed(int page, int row, const char *icon);
static void dots_show(void);
static void show_page(int page);
static void test_tap(int x, int y);
static void rot_test(int rot);
static void theme_test(int light);
static void test_touch(void);
static void value_tap(lv_point_t p);

static void ha_graph_changed(int graph, int row, const char *latest, const char *unit, const char *name,
                             const float *pts, int n, int64_t end, int hours, bool zero_based);
static void place_graph_value(void);
static float nice_ceil(float x);
static void ha_state_changed(ha_state_t state);
static void ha_brightness_changed(float value, float min, float max);
static void ha_update_done(bool ok, bool refresh);
static void ha_errors(const char *errors);
static void ha_setup(const char *name_entity, const char *name);
static void portal_shown(const char *ap);
static volatile bool s_in_portal;   /* the setup portal is running */
static void local_settings(ha_local_t *o);
static void esphome_cmd(esphome_setting_t setting, float value, const char *text);
static void esphome_board(esphome_board_t *o);
static void esphome_update(esphome_update_t *o);
static void esphome_update_cmd(bool install);
static bool s_busy = false;
static bool s_pres_on = false;        /* presentation mode (see "Presentation mode") */
static uint16_t s_pres_secs = 10;   /* a refresh or view change is on its way */
/* set locally, not yet confirmed by HA: HA's (older) value from a poll is ignored */
static bool s_theme_pending, s_orient_pending, s_bri_pending, s_pres_pending;
static float s_bri_min = 0, s_bri_max = 100;   /* the brightness helper's range (0-100 without one) */
static bool s_night;            /* night mode (issue #17), NVS "night" */
static uint8_t s_night_pct;     /* backlight % at night, 0 = off, NVS "nbri" */
static uint16_t s_timeout_s;    /* screen off after this idle time in seconds, 0 = never, NVS "scr_to_s" */
static uint8_t s_boot_bri = 100;   /* backlight % from NVS until HA (if it has the helper) answers */
static bool s_theme_known;     /* the theme entity's state is known (label shows the action) */
static bool s_offline_state = true;
static void apply_theme(void);
static void ui_refill(void);
static bool s_swiped = false;   /* this touch became a swipe: buttons ignore its release */
static bool s_light = BSP_EPAPER;   /* current theme (e-paper: always light) */
static int s_boot_page = -1;   /* page saved before the last reboot, until the pages exist */
static bool s_refreshing = false;
static void refresh_cb(lv_event_t *e);
static void view_select(int i);
static void cfg_test_open(int page);
/* Dashboard views for the view selector (LVGL lock) */
static layout_view_t s_views[LAYOUT_MAX_VIEWS];
static int s_nviews, s_cur_view = -1;
static char s_view_path[32];          /* chosen view, kept in NVS; "" = the first */
static bool s_view_pending = false;   /* a view change is on its way */
static void ha_views_changed(const layout_view_t *views, int n, int current);
static void view_pick_cb(lv_event_t *e);
static void dash_pick_cb(lv_event_t *e);
static bool s_ask_view;               /* dashboard picked in the modal: ask for the view next */
static lv_obj_t *s_choose;            /* dashboard / view modal (layer top), or NULL */
static void choose_open(bool dashboards);
static void ha_dashes_changed(const layout_view_t *dashes, int n, int current);
static layout_view_t s_dashes[LAYOUT_MAX_VIEWS];
static int s_ndash, s_cur_dash = -1;
static char s_dash_path[32];          /* chosen dashboard, kept in NVS; "" = none chosen yet: asked for on the board */
static int s_ha_page = -1;            /* page as the page helper last had it (0-based), -1 unknown */
/* Status icons: [0] on the main screen, [1] on the config panel */
static lv_obj_t *s_wifi_icon[2];
static lv_obj_t *s_ha_icon[2];
#ifndef BSP_HAS_BATTERY
#define BSP_HAS_BATTERY 0
#endif
#ifndef BSP_LVGL_STACK
#define BSP_LVGL_STACK (10 * 1024)
#endif
#if BSP_HAS_BATTERY
#include "bsp_battery.h"
#endif
static lv_obj_t *s_bat_icon[2];   /* battery %, left of the Wi-Fi icon (issue #119) */
static int s_bat_pct = -1;        /* last shown %, in 5 % steps; -1 = no battery */
static void status_icons_update(void);
static void title_update(void);

/* Rounded screen corners: 0 on boards without them (see graph_block) */
#ifndef BSP_HAS_TOUCH
#define BSP_HAS_TOUCH 1   /* 0: no touch panel, the buttons drive the choosers (e-paper) */
#endif
#ifndef BSP_CORNER_R
#define BSP_CORNER_R 0
#endif
#ifndef BSP_SAFE_INSET
#define BSP_SAFE_INSET 0
#endif
#ifndef BSP_CORNER_PAD
#define BSP_CORNER_PAD 0
#endif

/* Status line: page title, Wi-Fi icon, HA dot. Its background is STATUS_H + 4 high; the row sits
 * on its middle. On rounded screens (BSP_CORNER_PAD) the bar grows so the row clears the corners. */
#define STATUS_H   (30 + BSP_CORNER_PAD / 2)
#define STATUS_MID ((STATUS_H + 4) / 2)
#define STATUS_PAD (BSP_CORNER_PAD / 2)       /* the row's extra inset from the sides: the bar's
                                              * middle is lower than the corners' worst part */

/* the HA dot's distance from the right edge, and the gap between the status icons: tighter on
 * the small e-paper screen */
#define STATUS_EDGE (BSP_EPAPER ? 4 : 10)
#define STATUS_GAP  (BSP_EPAPER ? 4 : 6)

/* Wi-Fi symbol + HA dot in the top right corner of `parent` */
static void create_status_icons(lv_obj_t *parent, int set)
{
    lv_obj_t *dot = lv_obj_create(parent);
    lv_obj_remove_style_all(dot);
    lv_obj_set_size(dot, 10, 10);
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
    lv_obj_clear_flag(dot, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(dot, LV_ALIGN_TOP_RIGHT, -STATUS_EDGE - STATUS_PAD, STATUS_MID - 5);
    lv_obj_t *wifi = lv_label_create(parent);
    lv_label_set_text(wifi, LV_SYMBOL_WIFI);
    lv_obj_set_style_text_font(wifi, &lv_font_latin_14, 0);
#if BSP_EPAPER
    /* e-paper: no HA dot (its pulsing grey barely shows); the Wi-Fi icon takes its place */
    lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_align(wifi, LV_ALIGN_TOP_RIGHT, -STATUS_EDGE - STATUS_PAD, 0);
    lv_obj_update_layout(wifi);
    lv_obj_set_y(wifi, STATUS_MID - lv_obj_get_height(wifi) / 2);
#else
    lv_obj_align_to(wifi, dot, LV_ALIGN_OUT_LEFT_MID, -STATUS_GAP, 0);
#endif
    s_ha_icon[set] = dot;
    s_wifi_icon[set] = wifi;
#if BSP_HAS_BATTERY
    lv_obj_t *bat = lv_label_create(parent);
    lv_label_set_text(bat, "");
    lv_obj_set_style_text_font(bat, &lv_font_latin_14, 0);
    lv_obj_align_to(bat, wifi, LV_ALIGN_OUT_LEFT_MID, -STATUS_GAP, 0);
    lv_obj_add_flag(bat, LV_OBJ_FLAG_HIDDEN);
    s_bat_icon[set] = bat;
    s_bat_pct = -2;   /* new labels: shown on the next update */
#endif
}

#if BSP_HAS_BATTERY
/* Battery level in the status line, while a battery is connected. Kept in 5 % steps so an
 * e-paper screen isn't redrawn for ADC noise. LVGL task. */
#define BAT_PRESENT_V 2.5f   /* below: no battery on the connector */
static void battery_update(void)
{
    float v; int pct;
    int shown = bsp_battery_read(&v, &pct) && v >= BAT_PRESENT_V ? (pct + 2) / 5 * 5 : -1;
    if (shown == s_bat_pct) return;
    s_bat_pct = shown;
    for (int i = 0; i < 2; i++) {
        if (!s_bat_icon[i]) continue;
        if (shown < 0) { lv_obj_add_flag(s_bat_icon[i], LV_OBJ_FLAG_HIDDEN); continue; }
        lv_label_set_text_fmt(s_bat_icon[i], "%d%%", shown);
        /* its width changed: line its right edge up with the Wi-Fi icon again */
        lv_obj_update_layout(s_bat_icon[i]);
        lv_obj_align_to(s_bat_icon[i], s_wifi_icon[i], LV_ALIGN_OUT_LEFT_MID, -STATUS_GAP, 0);
        lv_obj_set_style_text_color(s_bat_icon[i], lv_color_hex(shown <= 10 ? (s_light ? 0x8E0E0E : 0xE74C3C)
                                                                 : (s_light ? 0x2B2E33 : 0x8A8F98)), 0);
        if (i == 0) lv_obj_clear_flag(s_bat_icon[i], LV_OBJ_FLAG_HIDDEN);
    }
    title_update();   /* the title makes room for the % */
    status_icons_update();
}
static void battery_timer_cb(lv_timer_t *t) { (void)t; battery_update(); }
#endif
static bool s_landscape = false;   /* orientation, kept in NVS */
static uint8_t s_rot = 0;          /* display rotation (lv_disp_rot_t: 0, 90, 180, 270), kept in NVS */
static bool s_auto_rot = false;    /* follow the board's physical orientation (IMU), kept in NVS */
static bool s_autorot_pending;     /* switched here, not yet confirmed by HA */
static void ha_autorot_changed(bool on);
static bool s_motion_wake = BSP_HAS_IMU;  /* IMU: pick up to wake, face down to sleep (issue #58), NVS "motion" */
static bool s_motion_pending;      /* switched here, not yet confirmed by HA */
static bool s_face_down;           /* lying face down (held for IMU_HOLD_MS) */
static void ha_motion_changed(bool on);
static bool s_saver;               /* clock screensaver instead of off at the timeout (issue #48), NVS "saver" */
static bool s_saver_pending;       /* switched here, not yet confirmed by HA */
static void ha_saver_changed(bool on);
static void saver_cb(lv_event_t *e);
static bool s_show_touch = true;    /* tap ripple and swipe trail (issue #91), NVS "touch" */
static void touch_cb(lv_event_t *e);
static bool s_show_fps;             /* LVGL's FPS / CPU label, NVS "fps" */
static void fps_cb(lv_event_t *e);
static void fps_apply(lv_timer_t *t);
static void saver_weather(int key, const char *cond, const char *temp, const char *unit);
static void saver_calendar(int key, const cal_event_t *ev, int n);
static void motion_cb(lv_event_t *e);
static void settle_poll(lv_timer_t *t);
static void auto_rot_cb(lv_event_t *e);
static void orient_save(void);
static void imu_init(i2c_master_bus_handle_t bus);
static void orient_cb(lv_event_t *e);
static void apply_rotation(void);

extern const lv_img_dsc_t bg_dark;
extern const lv_img_dsc_t bg_light;

/* ---- HA theme colours (issue #51): the view's theme replaces these where it sets them ---- */
static ha_theme_t s_ha_theme;      /* NVS "ui"/"theme" so the board starts in it */
static lv_color_t theme_col(bool light, int c, uint32_t def)
{
    return lv_color_hex(s_ha_theme.has[light] & (1u << c) ? s_ha_theme.rgb[light][c] : def);
}
#define COL_ACCENT(light) theme_col(light, THEME_PRIMARY, 0x03A9F4)        /* HA's primary */
#define COL_CARD(light)   theme_col(light, THEME_CARD, (light) ? 0xD5DAE0 : 0x3A3F47)

/* Theme background image (centred 320x320, covers both orientations), over the HA theme's
 * background colour */
static void set_screen_bg(lv_obj_t *scr, bool light)
{
    if (BSP_EPAPER) {   /* no background images on e-paper: plain white */
        lv_obj_set_style_bg_color(scr, lv_color_white(), 0);
        return;
    }
    lv_obj_set_style_bg_color(scr, theme_col(light, THEME_BG, light ? 0xFFFFFF : 0x000000), 0);
#if LAYOUT_GRID
    /* 320x480 / 480x320: the 320x320 image zoomed 1.5x (480 px) as the screen's first child,
     * so it covers the whole screen (a style background image can't be zoomed) */
    static const char BG_TAG[] = "bg";
    lv_obj_t *img = lv_obj_get_child_cnt(scr) ? lv_obj_get_child(scr, 0) : NULL;
    if (!img || lv_obj_get_user_data(img) != (void *)BG_TAG) {
        img = lv_img_create(scr);
        lv_obj_set_user_data(img, (void *)BG_TAG);
        lv_obj_move_to_index(img, 0);
        lv_obj_clear_flag(img, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(img, LV_OBJ_FLAG_IGNORE_LAYOUT);
    }
    lv_img_set_src(img, light ? &bg_light : &bg_dark);
    lv_img_set_zoom(img, 384);
    lv_img_set_antialias(img, false);
    lv_obj_center(img);
#else
    lv_obj_set_style_bg_img_src(scr, light ? &bg_light : &bg_dark, 0);
#endif
}
static void ha_landscape_changed(bool landscape);
static void ha_pres_changed(bool on, int secs);
static void ha_night_changed(int night, int pct, int timeout_s);
static void ui_save_u16(const char *key, uint16_t v);
static void ha_notify(const char *text);
static void screen_apply(void);
static void screen_init(void);
static void ui_save_u8(const char *key, uint8_t v);
static bool screen_wake(void);
static void ha_nav_changed(const char *dash, const char *view, int page);


/* Update mode (main/ota.c): a bare screen with the progress, nothing else running */
static char s_fw_msg[64];          /* last OTA status, kept across rebuilds */
static void update_mode_progress(ota_state_t st, int pct, const char *msg)
{
    static lv_obj_t *label, *bar;
    static char text[64];
    if (!lvgl_port_lock(0)) return;
    if (!label) {
        lv_obj_t *scr = lv_scr_act();
        lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
        lv_obj_t *t = lv_label_create(scr);
        lv_label_set_text(t, "Firmware update");
        lv_obj_set_style_text_color(t, lv_color_white(), 0);
        lv_obj_align(t, LV_ALIGN_CENTER, 0, -40);
        label = lv_label_create(scr);
        lv_obj_set_style_text_color(label, lv_color_hex(0xB4BBC2), 0);
        lv_obj_set_width(label, lv_disp_get_hor_res(NULL) * 150 / 172);
        lv_label_set_long_mode(label, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_align(label, LV_ALIGN_CENTER, 0, 0);
        bar = lv_bar_create(scr);
        lv_obj_set_size(bar, lv_disp_get_hor_res(NULL) * 132 / 172, 8);
        lv_obj_set_style_bg_color(bar, lv_color_hex(0x18BCF2), LV_PART_INDICATOR);
        lv_obj_align(bar, LV_ALIGN_CENTER, 0, 40);
    }
    snprintf(text, sizeof text, "%s", msg);
    lv_label_set_text_static(label, text);
    lv_bar_set_value(bar, pct, LV_ANIM_OFF);
    lvgl_port_unlock();
}

void app_main(void)
{
    i2c_master_bus_handle_t i2c_bus_handle;
    // Initialize NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND)
    {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);
#if CONFIG_PM_ENABLE && BSP_EPAPER
    /* #114: scale the CPU down and light-sleep between LVGL timers; Wi-Fi stays
     * in modem power save, so the board stays connected to HA. */
    const esp_pm_config_t pm = { .max_freq_mhz = 160, .min_freq_mhz = 40, .light_sleep_enable = true };
    esp_err_t pm_err = esp_pm_configure(&pm);
    if (pm_err != ESP_OK) ESP_LOGW(TAG, "power management: %s", esp_err_to_name(pm_err));
#endif
    icons_init();
    ota_boot();   /* a freshly updated image is confirmed once it has run a while */

    i2c_bus_handle = bsp_i2c_init();
    bsp_spi_init();
    bsp_display_init(&io_handle, &panel_handle, EXAMPLE_LCD_H_RES * EXAMPLE_LCD_DRAW_BUFF_HEIGHT);
    bsp_touch_init(&touch_handle, i2c_bus_handle, EXAMPLE_LCD_H_RES, EXAMPLE_LCD_V_RES, EXAMPLE_DISPLAY_ROTATION);

    ESP_ERROR_CHECK(app_lvgl_init());



    bsp_display_brightness_init();
    bsp_display_set_brightness(100);   /* the stored brightness follows once NVS is read */
    ota_run_pending(update_mode_progress);   /* update mode: never returns */
    if (ota_last_result(s_fw_msg, sizeof s_fw_msg)) ha_client_set_ota_result(s_fw_msg);

    if (lvgl_port_lock(0))
    {
        // lv_demo_benchmark();
        // lv_demo_music();
        nvs_handle_t nv;
        uint8_t land = 0;
        uint8_t page = 0;
        if (nvs_open("ui", NVS_READONLY, &nv) == ESP_OK) {
            nvs_get_u8(nv, "landscape", &land);
            uint8_t rot, ar;
            s_rot = land ? LV_DISP_ROT_90 : LV_DISP_ROT_NONE;
            if (nvs_get_u8(nv, "rot", &rot) == ESP_OK && rot <= LV_DISP_ROT_270 && (rot & 1) == (land ? 1 : 0)) s_rot = rot;
            if (nvs_get_u8(nv, "auto_rot", &ar) == ESP_OK) s_auto_rot = ar;
            if (nvs_get_u8(nv, "motion", &ar) == ESP_OK) s_motion_wake = ar;
            if (!BSP_HAS_IMU) s_auto_rot = s_motion_wake = false;   /* nothing to follow */
            if (nvs_get_u8(nv, "saver", &ar) == ESP_OK) s_saver = ar;
            if (nvs_get_u8(nv, "fps", &ar) == ESP_OK) s_show_fps = ar;
            if (nvs_get_u8(nv, "touch", &ar) == ESP_OK) s_show_touch = ar;
            size_t tlen = sizeof(s_ha_theme);   /* HA theme colours (issue #51) */
            if (nvs_get_blob(nv, "theme", &s_ha_theme, &tlen) != ESP_OK || tlen != sizeof(s_ha_theme)) memset(&s_ha_theme, 0, sizeof(s_ha_theme));
            if (nvs_get_u8(nv, "page", &page) == ESP_OK) s_boot_page = page;
            size_t vlen = sizeof(s_view_path);
            if (nvs_get_str(nv, "view", s_view_path, &vlen) != ESP_OK) s_view_path[0] = 0;
            uint8_t pon = 0;
            if (nvs_get_u8(nv, "pres_on", &pon) == ESP_OK) s_pres_on = pon;
            nvs_get_u16(nv, "pres_s", &s_pres_secs);
            uint8_t light, bri;
            if (nvs_get_u8(nv, "light", &light) == ESP_OK) { s_light = light || BSP_EPAPER; s_theme_known = true; }
            if (nvs_get_u8(nv, "bri", &bri) == ESP_OK) s_boot_bri = bri;
            uint8_t nt;
            if (nvs_get_u8(nv, "night", &nt) == ESP_OK) s_night = nt;
            if (nvs_get_u8(nv, "nbri", &nt) == ESP_OK) s_night_pct = nt > 100 ? 100 : nt;
            uint16_t ts;
            if (nvs_get_u16(nv, "scr_to_s", &ts) == ESP_OK) s_timeout_s = ts;
            else if (nvs_get_u8(nv, "scr_to", &nt) == ESP_OK) s_timeout_s = nt * 60 > 3600 ? 3600 : nt * 60;   /* older firmware: minutes */
            if (s_pres_secs < 1) s_pres_secs = 10;
            size_t dlen = sizeof(s_dash_path);
            if (nvs_get_str(nv, "dash", s_dash_path, &dlen) != ESP_OK) s_dash_path[0] = 0;
            nvs_close(nv);
        }
        s_landscape = land;
        apply_rotation();
        create_ui();
        button_init();
        imu_init(i2c_bus_handle);
        lv_timer_create(settle_poll, 200, NULL);
        lv_timer_create(fps_apply, 250, NULL);
#if BSP_HAS_BATTERY
        lv_timer_create(battery_timer_cb, 60000, NULL);
#endif
        screen_init();   /* sets the backlight */
        lvgl_port_unlock();
    }

    prov_load();
    bool boot_held = gpio_get_level(BUTTON_GPIO) == 0;   /* configured by button_init */
    if (prov_portal_requested() || boot_held || !prov_ready()) {
        screenshot_start();
        s_in_portal = true;   /* a long BOOT press now leaves it (button_poll) */
        prov_portal_run(HA_PORTAL_IDLE_S, portal_shown);   /* restarts, never returns */
    }

    setenv("TZ", HA_TIMEZONE, 1);   /* for local times on the graph axis */
    tzset();
    ha_client_set_error_cb(ha_errors);
    ha_client_set_setup_cb(ha_setup);
    ha_client_set_local_cb(local_settings);
    esphome_api_set_cmd_cb(esphome_cmd);
    esphome_api_set_board_cb(esphome_board);
    esphome_api_set_update_cb(esphome_update, esphome_update_cmd);
    ha_client_set_landscape_cb(ha_landscape_changed);
    ha_client_set_pres_cb(ha_pres_changed);
    ha_client_set_night_cb(ha_night_changed);
    ha_client_set_autorot_cb(ha_autorot_changed);
    ha_client_set_motion_cb(ha_motion_changed);
    ha_client_set_saver_cb(ha_saver_changed);
    ha_client_set_notify_cb(ha_notify);
    ha_client_set_layout_cb(ha_layout_changed);
    ha_client_set_theme_cb(ha_theme_changed);
    ha_client_set_busy_cb(ha_busy);
    ha_client_set_button_cb(ha_button_changed);
    ha_client_set_press_cb(ha_button_pressed);
    ha_client_set_picture_cb(ha_picture_changed);
    ha_client_set_weather_cb(ha_weather_changed);
    ha_client_set_forecast_cb(ha_forecast_changed);
    ha_client_set_calendar_cb(ha_calendar_changed);
    ha_client_set_climate_cb(ha_climate_changed);
    ha_client_set_media_cb(ha_media_changed);
    ha_client_set_light_cb(ha_light_changed);
    ha_client_set_alarm_cb(ha_alarm_changed);
    ha_client_set_alarm_result_cb(ha_alarm_result);
    ha_client_set_todo_cb(ha_todo_changed);
    ha_client_set_icon_cb(ha_icon_changed);
    ha_client_set_views_cb(ha_views_changed);
    ha_client_set_dashboards_cb(ha_dashes_changed);
    ha_client_set_nav_cb(ha_nav_changed);
    ha_client_set_dashboard(s_dash_path, s_view_path);
    screenshot_start();
    screenshot_set_touch_cb(test_touch);
    screenshot_set_page_cb(show_page);
    screenshot_set_tap_cb(test_tap);
    screenshot_set_view_cb(view_select);
    screenshot_set_rot_cb(rot_test);
    screenshot_set_theme_cb(theme_test);
    screenshot_set_cfg_cb(cfg_test_open);
    ha_client_start(ha_state_changed, ha_brightness_changed, ha_update_done, ha_sensor_changed, ha_graph_changed);
}

#include "config.h"
#include "nvs.h"
#include "names.h"
#include "tz.h"
#include "icons.h"
#include "esp_log.h"
#include "grid_page.h"   /* sizing rules (also used on the stacked, non-grid layout) */


/* Screen size in the current orientation (portrait 172x320, landscape 320x172) */
#define SCR_W  lv_disp_get_hor_res(NULL)
#define SCR_H  lv_disp_get_ver_res(NULL)
/* TILE_LAND: tiles laid out as landscape columns (small fonts). Never: landscape keeps the
 * dashboard's arrangement (rows stay stacked; a different layout is the dashboard's job), so
 * the portrait fonts are used in both orientations. */
#define TILE_LAND 0
#if LAYOUT_GRID
/* Text step of the tile being laid out (tile_ctx): 0 = today's sizes, 1/2 = 1.5x/2x when its
 * block has room; the value only takes the big (digits-only) fonts while its text is numeric */
static int s_ts, s_vs;
#define VFONT  (s_vs == 2 ? &lv_font_clock_72 : s_vs == 1 ? &lv_font_clock_56 : &lv_font_latin_36)
#define UFONT  (s_ts == 2 ? &lv_font_latin_36 : s_ts == 1 ? &lv_font_latin_28 : &lv_font_latin_22)
#define NFONT  (s_ts == 2 ? &lv_font_latin_28 : s_ts == 1 ? &lv_font_latin_22 : &lv_font_latin_16)
#define NAME_DY (((const lv_font_t *)VFONT)->line_height + 4)   /* name label below the value's top */
#define TEXT_STEP0() (s_ts = s_vs = 0)   /* graphs and others: today's sizes */
#else
#define VFONT  (TILE_LAND ? &lv_font_latin_28 : &lv_font_latin_36)
#define UFONT  (TILE_LAND ? &lv_font_latin_16 : &lv_font_latin_22)
#define NFONT  (TILE_LAND ? &lv_font_latin_14 : &lv_font_latin_16)
#define NAME_DY (TILE_LAND ? 34 : 44)       /* name label below the value's top */
#define TEXT_STEP0() ((void)0)
#endif

/* ---- Main screen: pages dragged left/right, with page dots at the bottom ----------
 * Sensor pages (temperature, humidity) first, then the graph page.
 * Rows share the height between the status line and the dots evenly. */
/* Rounded screen corners (AMOLED 1.8, radius BSP_CORNER_R): cards still fill their blocks, but a
 * card in a corner keeps its text and controls clear of the arc (graph_block); the status icons,
 * page title and config header move BSP_CORNER_PAD more from the sides, the config rows' text
 * BSP_SAFE_INSET */
#define CARD_INSET 0                     /* gap between a card panel and its block: none, cards
                                          * meet the screen edges and their neighbours */
#define BTN_INSET  8                     /* buttons keep a gap inside their block */
#define TOP_M      0                     /* pages start this close to the top: the status line
                                          * floats over them and fades out like the page dots */
#define DOTS_H     22                    /* bottom strip for the page dots (config panel) */
#define BOTTOM_M   0                     /* page content reaches this close to the bottom: the
                                          * page dots float over it and fade out */
#define DOTS_SHOW_MS 3000                /* page dots fade out this long after the last touch */
#define PAGE_W     SCR_W
#define SWIPE_MIN  (LAYOUT_GRID ? 12 : 40)   /* drag distance that flips the page (ThingPulse: a short flick) */
static BSP_BIG_BSS ha_layout_t s_layout;                  /* pages from the HA dashboard (LVGL lock) */
#define PAGE_COUNT (s_layout.count)
#define KIND(pg, i)  (s_layout.pages[pg].items[i].kind)   /* each card is its own block */
#define ROWS(pg)     (s_layout.pages[pg].count)

/* Where row i's value goes: rows stacked, in both orientations.
 * cx = horizontal centre, y = top of the value. */
static void value_pos(int pg, int i, lv_coord_t *cx, lv_coord_t *y);
/* Top of a value label whose digits are centred on y = c (name and icon hang off it) */
static lv_coord_t value_digit_h(void)
{
    const lv_font_t *f = VFONT;
    lv_font_glyph_dsc_t g;
    return lv_font_get_glyph_dsc(f, &g, '0', 0) ? g.box_h + g.ofs_y : f->line_height / 2;
}
static lv_coord_t value_top(lv_coord_t c)
{
    const lv_font_t *f = VFONT;
    lv_font_glyph_dsc_t g;
    lv_coord_t digit_h = lv_font_get_glyph_dsc(f, &g, '0', 0) ? g.box_h + g.ofs_y : f->line_height / 2;
    lv_coord_t baseline = f->line_height - f->base_line;   /* from the label's top */
    return c - baseline + digit_h / 2;
}

static lv_coord_t row_y(int i, int rows)
{
    lv_coord_t slot = (SCR_H - TOP_M - BOTTOM_M) / LV_MAX(rows, 1);
    return value_top(TOP_M + i * slot + slot / 2);
}

static lv_obj_t *s_strip = NULL;                         /* all pages side by side */
static lv_obj_t *s_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_val[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_unit[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_dot[LAYOUT_MAX_PAGES];
static lv_obj_t *s_dots_box;                             /* pill holding the dots, fades */
static lv_timer_t *s_dots_timer;

static bool s_dots_on = true;     /* within DOTS_SHOW_MS of the last touch */
static bool s_status_quiet;       /* HA fine and nothing being read: the HA dot may fade */
static bool s_wifi_quiet;         /* Wi-Fi connected: its icon may fade */

static void dots_opa_cb(void *o, int32_t v) { lv_obj_set_style_opa(o, v, 0); }
static void fade_obj(lv_obj_t *o, lv_opa_t to, uint32_t ms)
{
    if (!o) return;
    lv_anim_del(o, dots_opa_cb);
    lv_opa_t from = lv_obj_get_style_opa(o, 0);
    if (from == to) return;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, dots_opa_cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_time(&a, ms);
    lv_anim_start(&a);
}
static void dots_fade(lv_opa_t to, uint32_t ms) { fade_obj(s_dots_box, to, ms); }

/* Main-screen status icons: shown on touch and whenever something needs attention */
static lv_obj_t *s_status_bg;      /* status line background, shown on touch */
static lv_obj_t *s_page_title, *s_title_icon;
static void status_icons_update(void)
{
    /* page title, its icon and the bar behind the status line: only while touched */
    fade_obj(s_status_bg, s_dots_on ? LV_OPA_COVER : LV_OPA_TRANSP, s_dots_on ? 200 : 600);
    fade_obj(s_page_title, s_dots_on ? LV_OPA_COVER : LV_OPA_TRANSP, s_dots_on ? 200 : 600);
    fade_obj(s_title_icon, s_dots_on ? LV_OPA_COVER : LV_OPA_TRANSP, s_dots_on ? 200 : 600);
    bool ha = s_dots_on || !s_status_quiet, wifi = s_dots_on || !s_wifi_quiet;   /* refresh: HA dot only */
    fade_obj(s_wifi_icon[0], wifi ? LV_OPA_COVER : LV_OPA_TRANSP, wifi ? 200 : 600);
    fade_obj(s_ha_icon[0], ha ? LV_OPA_COVER : LV_OPA_TRANSP, ha ? 200 : 600);
    bool bat = s_dots_on || (s_bat_pct >= 0 && s_bat_pct <= 10);   /* low battery: stays */
    fade_obj(s_bat_icon[0], bat ? LV_OPA_COVER : LV_OPA_TRANSP, bat ? 200 : 600);
}

static void dots_timer_cb(lv_timer_t *t)
{
    (void)t;
    lv_timer_pause(s_dots_timer);
    s_dots_on = false;
    dots_fade(LV_OPA_TRANSP, 600);
    status_icons_update();
}

/* Show the page dots now; they fade out DOTS_SHOW_MS later (restarted by every touch) */
static void dots_show(void)
{
    s_dots_on = true;
    status_icons_update();
    if (!s_dots_box) return;
    dots_fade(LV_OPA_COVER, 200);
    if (!s_dots_timer) s_dots_timer = lv_timer_create(dots_timer_cb, DOTS_SHOW_MS, NULL);
    lv_timer_reset(s_dots_timer);
    lv_timer_resume(s_dots_timer);
}
static int s_page = 0;
/* s_page_title, s_title_icon: page name and its icon, left side of the status line */

/* graph page */
/* graphs: one set per page and row; s_gi = GI(page, row) selects which one the s_g_* / s_chart
 * names mean */
#define GI(pg, row)  ((pg) * LAYOUT_MAX_ROWS + (row))
#define GPG(gi)      ((gi) / LAYOUT_MAX_ROWS)
#define GROW(gi)     ((gi) % LAYOUT_MAX_ROWS)
#define GRAPHS       (LAYOUT_MAX_PAGES * LAYOUT_MAX_ROWS)
static int s_gi = 0;
static lv_obj_t *s_g_name_[GRAPHS], *s_g_val_[GRAPHS], *s_g_unit_[GRAPHS], *s_chart_[GRAPHS];
static lv_chart_series_t *s_chart_ser_[GRAPHS];
#define s_g_name    s_g_name_[s_gi]
#define s_g_val     s_g_val_[s_gi]
#define s_g_unit    s_g_unit_[s_gi]
#define s_chart     s_chart_[s_gi]
#define s_chart_ser s_chart_ser_[s_gi]


/* ---- Card icons (values, graphs, buttons): Material Design Icons from HA ---- */
static lv_obj_t *s_icon[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_img_dsc_t s_icon_dsc[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static uint8_t *s_icon_px[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* resampled bitmap (not 24 px), owned */
static uint8_t s_icon_sz[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static BSP_BIG_BSS char s_icon_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS][48];   /* kept across UI rebuilds */
#define ICON_GAP 6
#define ABOVE_PAD 16   /* room around a value with the big icon above it: icon-value and value-name */
#define GRAPH_ICON 32   /* px, the icon at a graph card's top right (more in big blocks, graph_icon_sz) */
/* the card has room set aside for an icon (unless show_icon: false) */
static bool icon_slot(int pg, int i)
{
    uint8_t k = KIND(pg, i);
    return (k == LAYOUT_VALUES || k == LAYOUT_GRAPH || k == LAYOUT_BUTTONS || k == LAYOUT_GLANCE || k == LAYOUT_ENTITIES) &&
           s_layout.pages[pg].items[i].icon[0] != '-';
}
/* portrait tiles: icon on the left of the value, which moves right by this much */
/* portrait tiles: the icon sits left of the centred value; this much room is kept free on
 * both sides of it */
#define ICON_SHIFT(pg, i) (!TILE_LAND && !ICON_ABOVE(pg, i) && KIND(pg, i) == LAYOUT_VALUES && icon_slot(pg, i) ? ICON_SIZE + ICON_GAP : 0)

static void icon_show(int pg, int i)
{
    lv_obj_t *o = s_icon[pg][i];
    if (!o) return;
    const uint8_t *bm = icon_bitmap(s_icon_name[pg][i]);
    if (!bm) { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); return; }
    int n = s_icon_sz[pg][i] ? s_icon_sz[pg][i] : ICON_SIZE;
    if (n != ICON_SIZE) {                 /* LVGL can't zoom alpha-only images: resample */
        if (!s_icon_px[pg][i]) s_icon_px[pg][i] = malloc(n * n / 2);
        if (!s_icon_px[pg][i]) { lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN); return; }
        icon_scale(bm, s_icon_px[pg][i], n);
        bm = s_icon_px[pg][i];
    }
    lv_img_dsc_t *d = &s_icon_dsc[pg][i];
    d->header.always_zero = 0;
    d->header.cf = LV_IMG_CF_ALPHA_4BIT;
    d->header.w = n;
    d->header.h = n;
    d->data_size = n * n / 2;
    d->data = bm;
    lv_img_cache_invalidate_src(d);
    lv_img_set_src(o, d);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void icons_free(void)
{
    for (int p = 0; p < LAYOUT_MAX_PAGES; p++)
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++) { free(s_icon_px[p][i]); s_icon_px[p][i] = NULL; }
    memset(s_icon_sz, 0, sizeof(s_icon_sz));
}

static lv_obj_t *icon_create(lv_obj_t *parent, int pg, int i, lv_color_t color, int size)
{
    lv_obj_t *o = lv_img_create(parent);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(o, size, size);
    s_icon_sz[pg][i] = size;
    lv_obj_set_style_img_recolor(o, color, 0);
    lv_obj_set_style_img_recolor_opa(o, LV_OPA_COVER, 0);
    s_icon[pg][i] = o;
    icon_show(pg, i);
    return o;
}

/* Page title in the status line, with the heading's icon in front when it has one */
static lv_img_dsc_t s_title_icon_dsc;
#define TITLE_ICON 20   /* px (even: 4 bpp rows), a bit bigger than the Wi-Fi symbol */
static void title_update(void)
{
    if (!s_page_title) return;
    const layout_page_t *p = &s_layout.pages[s_page];
    lv_label_set_text(s_page_title, p->title);
    const uint8_t *bm = p->title[0] ? icon_bitmap(p->title_icon) : NULL;
    lv_coord_t x = 10 + STATUS_PAD;
    if (s_title_icon) {
        if (bm) {
            static uint8_t px[TITLE_ICON * TITLE_ICON / 2];
            icon_scale(bm, px, TITLE_ICON);   /* LVGL can't zoom alpha-only images */
            s_title_icon_dsc.header.cf = LV_IMG_CF_ALPHA_4BIT;
            s_title_icon_dsc.header.w = TITLE_ICON;
            s_title_icon_dsc.header.h = TITLE_ICON;
            s_title_icon_dsc.data_size = sizeof(px);
            s_title_icon_dsc.data = px;
            lv_img_cache_invalidate_src(&s_title_icon_dsc);
            lv_img_set_src(s_title_icon, &s_title_icon_dsc);
            lv_obj_clear_flag(s_title_icon, LV_OBJ_FLAG_HIDDEN);
            x = 8 + STATUS_PAD + TITLE_ICON + 5;
        } else lv_obj_add_flag(s_title_icon, LV_OBJ_FLAG_HIDDEN);
    }
    lv_obj_set_pos(s_page_title, x, STATUS_MID - lv_font_latin_16.line_height / 2);   /* centred on the status icons */
    /* short of the status icons: the battery %, else the Wi-Fi icon (and the HA dot) */
    lv_obj_t *left = s_bat_pct >= 0 && s_bat_icon[0] ? s_bat_icon[0] : s_wifi_icon[0];
    lv_coord_t right = SCR_W - 52 - STATUS_PAD;
    if (left) { lv_obj_update_layout(left); right = lv_obj_get_x(left) - 6; }
    lv_obj_set_width(s_page_title, right - x);
}

/* The two text colours of the cards: MAIN for values, SEC for everything around them
 * (names, titles, units, icons, ...): lighter than MAIN in light mode, darker in dark mode */
#define COL_MAIN(light) theme_col(light, THEME_TEXT, (light) ? 0x2D4152 : 0xE1E4E7)   /* light: HA's tile text */
#define COL_SEC(light)  theme_col(light, THEME_TEXT2, (light) ? 0x3A4C5D : 0xB4BBC2)
static lv_color_t icon_color(void) { return COL_SEC(s_light); }

static void graph_block(int gi, lv_area_t *a);
static void card_block(int gi, lv_area_t *a);
static void value_pos(int pg, int i, lv_coord_t *cx, lv_coord_t *y);
#if LAYOUT_GRID
#include "grid_page.h"
/* every item's block on HA's card grid, recomputed by create_pages (rotation, new layout) */
static BSP_BIG_BSS grid_block_t s_blk[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
#define ITEM_SHOWN(pg, i) (s_blk[pg][i].shown)
static uint8_t s_step[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* tiles' text step, set by create_pages */
static void tile_ctx(int pg, int i)
{
    s_ts = s_step[pg][i];
    s_vs = s_ts && s_val[pg][i] && grid_text_is_numeric(lv_label_get_text(s_val[pg][i])) ? s_ts : 0;
}
#define TILE_CTX(pg, i) tile_ctx(pg, i)
/* Big icon above the value (issue #96) on tall 2x tiles: its size, 0 = beside the value */
static int tile_icon_above(int pg, int i)
{
    if (KIND(pg, i) != LAYOUT_VALUES || !icon_slot(pg, i)) return 0;
    lv_area_t b;
    graph_block(GI(pg, i), &b);
    return grid_icon_above(lv_area_get_width(&b), lv_area_get_height(&b), s_step[pg][i]);
}
#define ICON_ABOVE(pg, i) tile_icon_above(pg, i)
#define TILE_ICON_SIZE(pg, i) (ICON_ABOVE(pg, i) ? ICON_ABOVE(pg, i) : ICON_SIZE * (2 + s_step[pg][i]) / 2)
/* a tile shows its name below the value only when the block has a second row's height */
#define TILE_NAME_SHOWN(b) (lv_area_get_height(b) >= GRID_ROW_H + GRID_GAP)
static void blocks_compute(void)
{
    memset(s_blk, 0, sizeof(s_blk));
    for (int pg = 0; pg < PAGE_COUNT; pg++) {
        const layout_page_t *p = &s_layout.pages[pg];
        grid_page_blocks(p, SCR_W, SCR_H - TOP_M - BOTTOM_M, s_blk[pg]);
        for (int k = 0; k < p->ncards; k++) {   /* glance: cells flow 4 per row, as in HA */
            const layout_card_t *c = &p->cards[k];
            if (!c->n || p->items[c->first].kind != LAYOUT_GLANCE || !s_blk[pg][c->first].shown) continue;
            grid_block_t *f = &s_blk[pg][c->first], *l = &s_blk[pg][c->first + c->n - 1];
            int x1 = f->x1, x2 = f->x2, y1 = f->y1, y2 = l->y2;
            int cols = LV_MIN(c->n, 4), rows = (c->n + 3) / 4;
            for (int j = 0; j < c->n; j++) {
                grid_block_t *b = &s_blk[pg][c->first + j];
                int r = j / 4, col = j % 4;
                b->x1 = x1 + col * (x2 - x1 + 1) / cols;
                b->x2 = x1 + (col + 1) * (x2 - x1 + 1) / cols - 1;
                b->y1 = y1 + r * (y2 - y1 + 1) / rows;
                b->y2 = y1 + (r + 1) * (y2 - y1 + 1) / rows - 1;
            }
        }
    }
}
#include "grid.h"
#else
#define ITEM_SHOWN(pg, i) 1
#define TILE_CTX(pg, i) ((void)0)
#define TILE_ICON_SIZE(pg, i) ICON_SIZE
#define TILE_NAME_SHOWN(b) 1
#define ICON_ABOVE(pg, i) 0
#endif
#define TEXT_PAD 12  /* text inside a card stays this far from its edges (issue #84); charts and icons don't */
#define GRAPH_X TEXT_PAD   /* left margin of a graph's name and value inside its block */
#define GRAPH_Y 6          /* top margin of a graph's name */
static int graph_icon_sz(int gi)
{
    lv_area_t b;
    graph_block(gi, &b);
    return grid_graph_icon(lv_area_get_width(&b), lv_area_get_height(&b));
}
/* Tiles: left of the value (portrait) or above it (landscape columns); graphs: top right */
static void icon_place(int pg, int i)
{
    lv_obj_t *o = s_icon[pg][i];
    if (!o) return;
#if LAYOUT_GRID
    if (KIND(pg, i) == LAYOUT_HEADING) return;   /* placed once by create_heading */
#endif
    if (KIND(pg, i) == LAYOUT_GRAPH) {
        lv_area_t b;
        graph_block(GI(pg, i), &b);
        lv_obj_set_pos(o, b.x2 + 1 - 10 + 2 - graph_icon_sz(GI(pg, i)), b.y1 + 2);   /* icon: where it was */
        return;
    }
    lv_coord_t cx, y;
    value_pos(pg, i, &cx, &y);
    const lv_font_t *vf = VFONT;
    lv_coord_t isz = lv_obj_get_width(o);   /* grows with the text on the grid */
    if (KIND(pg, i) == LAYOUT_VALUES && ICON_ABOVE(pg, i)) {   /* big icon centred above the value */
        lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        if (!icon_bitmap(s_icon_name[pg][i])) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(o, cx - isz / 2, y + vf->line_height - vf->base_line - value_digit_h() - ABOVE_PAD - isz);
        return;
    }
    if (TILE_LAND) lv_obj_set_pos(o, cx - isz / 2, y - isz - 2);
    else {                                /* just left of the (centred) value */
        lv_coord_t x = 6;
        if (s_val[pg][i]) {
            lv_obj_update_layout(s_val[pg][i]);
            x = lv_obj_get_x(s_val[pg][i]) - ICON_GAP - isz;
        }
        /* a wide value takes the room: no icon rather than a cut value */
        if (x < 2) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
        else if (icon_bitmap(s_icon_name[pg][i])) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_pos(o, LV_MAX(x, 2), y + (vf->line_height - isz) / 2);
    }
}

/* Centre the value horizontally in its row and hang the unit off its right side,
 * on the same baseline. Call after changing either text (LVGL lock held). */
static void value_pos(int pg, int i, lv_coord_t *cx, lv_coord_t *y)
{
#if LAYOUT_GRID
    {   /* centred in the card's block; value + name as a pair when the name fits below */
        if (KIND(pg, i) == LAYOUT_VALUES) TILE_CTX(pg, i); else TEXT_STEP0();
        lv_area_t b;
        graph_block(GI(pg, i), &b);
        *cx = (b.x1 + b.x2 + 1) / 2;
        lv_coord_t c = (b.y1 + b.y2 + 1) / 2 - (TILE_NAME_SHOWN(&b) ? NAME_DY / 2 - 4 : 0);
        if (KIND(pg, i) == LAYOUT_VALUES) c += ICON_ABOVE(pg, i) / 2;   /* icon + its gap above, name's gap below: the pads cancel */
        *y = value_top(c);
        return;
    }
#endif
    *cx = SCR_W / 2;
    *y = row_y(i, ROWS(pg));
}

/* ---- Name labels: shortened when too wide ---- */
static BSP_BIG_BSS char s_full[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS][32];   /* names before shortening */

static int name_width(const char *txt, void *ctx)
{
    (void)ctx;
    lv_point_t sz;
    lv_txt_get_size(&sz, txt, NFONT, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}

/* Widest a name may be: its block (row/column) minus the margins */
static lv_coord_t name_max_w(int pg, int i)
{
    lv_area_t b;
    graph_block(GI(pg, i), &b);
    lv_coord_t w = lv_area_get_width(&b) - (KIND(pg, i) == LAYOUT_GRAPH ? 2 * GRAPH_X : 8);
    /* room for the icon: right of a graph's name, left of a portrait tile's centred value */
    if (KIND(pg, i) == LAYOUT_GRAPH && icon_slot(pg, i)) w -= graph_icon_sz(GI(pg, i)) + ICON_GAP - 2;
    w -= 2 * ICON_SHIFT(pg, i);
    return w;
}

/* Text centred on cx below the value; ends in "..." if it still doesn't fit */
static void set_name_label(lv_obj_t *l, const char *txt, lv_coord_t max_w, lv_coord_t cx, lv_coord_t y, bool left, int lines)
{
    lv_label_set_text(l, txt);
    bool fits = name_width(txt, NULL) <= max_w;
    lv_label_set_long_mode(l, fits ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
    lv_obj_set_width(l, fits ? LV_SIZE_CONTENT : max_w);
    /* up to `lines` lines: with a growing height LONG_DOT wraps on instead of ending in "..." */
    lv_obj_set_height(l, fits ? LV_SIZE_CONTENT : lv_obj_get_style_text_font(l, 0)->line_height * lines);
    lv_obj_set_style_text_align(l, left ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
    if (left) lv_obj_align(l, LV_ALIGN_TOP_LEFT, cx, y + NAME_DY);
    else lv_obj_align(l, LV_ALIGN_TOP_MID, cx - SCR_W / 2, y + NAME_DY);
}

/* Re-apply all row names of value page pg, dropping words they all share if one is too wide */
static void graph_name_pos(lv_coord_t *cx, lv_coord_t *y);
static void page_names_update(int pg)
{
    int saved_gi = s_gi;
    /* tiles and graphs are shortened as separate groups (shared words within each kind) */
    static const uint8_t kinds[] = { LAYOUT_VALUES, LAYOUT_GRAPH };
    for (int k = 0; k < 2; k++) {
        char n[LAYOUT_MAX_ROWS][32];
        int idx[LAYOUT_MAX_ROWS], cnt = 0;
        lv_coord_t max_w = LV_COORD_MAX;
        for (int i = 0; i < ROWS(pg); i++) {
            if (KIND(pg, i) != kinds[k]) continue;
            strcpy(n[cnt], s_full[pg][i]);
            idx[cnt++] = i;
            max_w = LV_MIN(max_w, name_max_w(pg, i));
        }
        if (!cnt) continue;
        if (kinds[k] == LAYOUT_VALUES) TILE_CTX(pg, idx[0]); else TEXT_STEP0();
        names_abbreviate(n, cnt, max_w, name_width, NULL);
        for (int c = 0; c < cnt; c++) {
            int i = idx[c];
            lv_coord_t cx, y;
            if (kinds[k] == LAYOUT_GRAPH) {   /* left-aligned at the top of the graph block */
                s_gi = GI(pg, i);
                if (!s_g_name) continue;
                TEXT_STEP0();
                graph_name_pos(&cx, &y);
                set_name_label(s_g_name, n[c], name_max_w(pg, i), cx, y - NAME_DY, true, 1);
            } else {
                if (!s_name[pg][i]) continue;
                value_pos(pg, i, &cx, &y);
                lv_obj_set_style_text_font(s_name[pg][i], NFONT, 0);
                /* tiles: the full card width (the icon sits beside the value, not the name);
                 * portrait rows have room for a second line */
                lv_area_t b;
                graph_block(GI(pg, i), &b);
                set_name_label(s_name[pg][i], TILE_LAND ? n[c] : s_full[pg][i],
                               lv_area_get_width(&b) - 8, cx, y + (KIND(pg, i) == LAYOUT_VALUES && ICON_ABOVE(pg, i) ? ABOVE_PAD : 0), false, TILE_LAND ? 1 : 2);
                if (TILE_NAME_SHOWN(&b)) lv_obj_clear_flag(s_name[pg][i], LV_OBJ_FLAG_HIDDEN);
                else lv_obj_add_flag(s_name[pg][i], LV_OBJ_FLAG_HIDDEN);   /* one-row tile: value only */
            }
        }
    }
    s_gi = saved_gi;
}

/* A value plus its unit wider than max_w (long text states) ends in "..." on one line */
static void fit_value(lv_obj_t *val, lv_obj_t *unit, lv_coord_t max_w)
{
    lv_point_t vs, us;
    lv_txt_get_size(&vs, lv_label_get_text(val), VFONT, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_txt_get_size(&us, lv_label_get_text(unit), UFONT, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_coord_t room = max_w - (us.x ? us.x + 3 : 0);
    bool fits = vs.x <= room;
    lv_label_set_long_mode(val, fits ? LV_LABEL_LONG_WRAP : LV_LABEL_LONG_DOT);
    lv_obj_set_width(val, fits ? LV_SIZE_CONTENT : LV_MAX(room, 20));
    lv_obj_set_height(val, fits ? LV_SIZE_CONTENT : ((const lv_font_t *)VFONT)->line_height);
}

/* Value centred on cx with the unit hanging off its right side, same baseline */
static void page_relayout(int pg);
/* left = false: value centred on x; left = true: value's left edge at x */
static void place_pair(lv_obj_t *val, lv_obj_t *unit, lv_coord_t x, lv_coord_t y, bool left)
{
    /* align on the untranslated positions; page_relayout re-applies the active shifts */
    lv_obj_set_style_translate_x(val, 0, 0);
    lv_obj_set_style_translate_y(val, 0, 0);
    lv_obj_set_style_translate_x(unit, 0, 0);
    lv_obj_set_style_translate_y(unit, 0, 0);
    if (left) lv_obj_align(val, LV_ALIGN_TOP_LEFT, x, y);
    else lv_obj_align(val, LV_ALIGN_TOP_MID, x - SCR_W / 2, y);
    lv_obj_update_layout(val);
    lv_obj_align_to(unit, val, LV_ALIGN_OUT_RIGHT_BOTTOM, 3,
                    -(((const lv_font_t *)VFONT)->base_line - ((const lv_font_t *)UFONT)->base_line));
}

static bool s_crisp[LAYOUT_MAX_PAGES * LAYOUT_MAX_ROWS];   /* see "Tapped value grows" */
static void crisp_off(int g);
static void crisp_on(int g);
static void place_value(int pg, int row)
{
    lv_coord_t cx, y;
    int g = GI(pg, row);
    bool crisp = s_crisp[g];
    crisp_off(g);
    value_pos(pg, row, &cx, &y);
#if LAYOUT_GRID
    lv_obj_set_style_text_font(s_val[pg][row], VFONT, 0);   /* numeric <-> text changes the step */
    lv_obj_set_style_text_font(s_unit[pg][row], UFONT, 0);
    if (s_name[pg][row]) lv_obj_set_style_text_font(s_name[pg][row], NFONT, 0);
#endif
    place_pair(s_val[pg][row], s_unit[pg][row], cx, y, false);
    icon_place(pg, row);                  /* follows the value's width */
    page_relayout(pg);
    if (crisp) crisp_on(g);
}

/* Sensor text and page dot colours for the current theme. LVGL lock must be held. */
/* ---- Button pages ---- */
static lv_obj_t *s_btn[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_btn_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_btn_state[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static ha_btn_state_t s_btn_st[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static bool s_btn_pending[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* tapped, waiting for HA */
#define BTN_ON_COLOR 0xFFC107   /* HA's amber for "on" */
#define BTN_OPA      LV_OPA_40 /* buttons are 60 % transparent */

static void btn_pulse_cb(void *obj, int32_t v) { lv_obj_set_style_bg_opa(obj, (lv_opa_t)v, 0); }

/* Colours and text for one button from its state; pending buttons pulse */
static void btn_paint(int pg, int i)
{
    lv_obj_t *b = s_btn[pg][i];
    if (!b) return;
    ha_btn_state_t st = s_btn_st[pg][i];
    lv_color_t text = s_light ? lv_color_hex(0x1C1C1E) : lv_color_white();
    lv_color_t bg = COL_CARD(s_light);
    const char *label = "--";
    switch (st) {
    case HA_BTN_ON:     bg = lv_color_hex(BTN_ON_COLOR); text = lv_color_hex(0x1C1C1E); label = "On"; break;
    case HA_BTN_OFF:    label = "Off"; break;
    case HA_BTN_SCRIPT: label = "Run"; break;
    case HA_BTN_SCENE:  label = "Activate"; break;
    case HA_BTN_PRESS:  label = ""; break;   /* no state line (hidden in create_button) */
    default: break;
    }
    lv_obj_set_style_bg_color(b, bg, 0);
    /* on: dark text on amber; otherwise the card colours (state = value colour, name and icon
     * secondary; unavailable: all secondary) */
    lv_color_t name = st == HA_BTN_ON ? text : COL_SEC(s_light);
    lv_color_t state = st == HA_BTN_ON ? text : st == HA_BTN_UNAVAILABLE ? COL_SEC(s_light) : COL_MAIN(s_light);
    lv_obj_set_style_text_color(s_btn_name[pg][i], name, 0);
    lv_obj_set_style_text_color(s_btn_state[pg][i], state, 0);
    if (s_icon[pg][i]) lv_obj_set_style_img_recolor(s_icon[pg][i], name, 0);
    lv_label_set_text(s_btn_state[pg][i], label);
    bool running = lv_anim_get(b, btn_pulse_cb) != NULL;
    if (s_btn_pending[pg][i] && !running) {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, b);
        lv_anim_set_exec_cb(&a, btn_pulse_cb);
        lv_anim_set_values(&a, BTN_OPA, LV_OPA_10);
        lv_anim_set_time(&a, 400);
        lv_anim_set_playback_time(&a, 400);
        lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
        lv_anim_start(&a);
    } else if (!s_btn_pending[pg][i] && running) {
        lv_anim_del(b, btn_pulse_cb);
        lv_obj_set_style_bg_opa(b, BTN_OPA, 0);
    }
}

/* Short colour flash (scripts/scenes, or red when HA refused a tap) */
static void btn_flash_end(lv_timer_t *t)
{
    int idx = (int)(intptr_t)t->user_data;
    btn_paint(idx / LAYOUT_MAX_ROWS, idx % LAYOUT_MAX_ROWS);
    lv_timer_del(t);
}

static void btn_flash(int pg, int i, uint32_t color)
{
    if (!s_btn[pg][i]) return;
    lv_obj_set_style_bg_color(s_btn[pg][i], lv_color_hex(color), 0);
    lv_timer_t *t = lv_timer_create(btn_flash_end, 400, (void *)(intptr_t)(pg * LAYOUT_MAX_ROWS + i));
    lv_timer_set_repeat_count(t, 1);
}

/* Button card: a rounded translucent rectangle filling its block */
static void create_button(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    card_block(GI(pg, i), &blk);
    lv_obj_t *b = lv_obj_create(page);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_bg_opa(b, BTN_OPA, 0);
    /* full gap at the screen edges, half towards a neighbour (whose half makes it whole) */
    lv_coord_t l = blk.x1 <= 0 ? BTN_INSET : BTN_INSET / 2, r = blk.x2 >= SCR_W - 1 ? BTN_INSET : BTN_INSET / 2;
    lv_coord_t t = blk.y1 <= TOP_M ? BTN_INSET : BTN_INSET / 2, bt = blk.y2 >= SCR_H - 1 - BOTTOM_M ? BTN_INSET : BTN_INSET / 2;
    lv_obj_set_size(b, lv_area_get_width(&blk) - l - r, lv_area_get_height(&blk) - t - bt);
    lv_obj_set_pos(b, blk.x1 + l, blk.y1 + t);
    lv_obj_update_layout(b);
    lv_coord_t inner = lv_obj_get_width(b) - 16;
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    s_btn_name[pg][i] = lv_label_create(b);
    lv_obj_set_style_text_font(s_btn_name[pg][i], &lv_font_latin_16, 0);
    lv_label_set_long_mode(s_btn_name[pg][i], LV_LABEL_LONG_DOT);
    lv_obj_set_width(s_btn_name[pg][i], inner);
    lv_obj_set_height(s_btn_name[pg][i], lv_font_latin_16.line_height);   /* one line, "..." */
    lv_obj_set_style_text_align(s_btn_name[pg][i], LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(s_btn_name[pg][i], it->name[0] ? it->name : it->entity);
    s_btn_state[pg][i] = lv_label_create(b);
    lv_obj_set_style_text_font(s_btn_state[pg][i], &lv_font_latin_14, 0);
    /* icon above name and state, all centred as one column: 2x icon when there is room,
     * none when the button is too short for it */
    lv_coord_t h = lv_obj_get_height(b), nh = lv_font_latin_16.line_height, sh = lv_font_latin_14.line_height;
    lv_coord_t text = nh + 2 + sh, ih = 0;
    /* button / input_button entities have no state worth showing: icon and name only */
    if (!strncmp(it->entity, "button.", 7) || !strncmp(it->entity, "input_button.", 13)) {
        text = nh;
        lv_obj_add_flag(s_btn_state[pg][i], LV_OBJ_FLAG_HIDDEN);
    }
    if (icon_slot(pg, i)) {
        ih = grid_button_icon(inner, h, text);
        if (ih) { /* fits with state */ }
        else if (h - 8 >= nh + 2 + ICON_SIZE) {   /* short: icon and name, like HA, no state line */
            ih = ICON_SIZE;
            text = nh;
            lv_obj_add_flag(s_btn_state[pg][i], LV_OBJ_FLAG_HIDDEN);
        }
    }
    lv_coord_t gap = ih ? (ih > ICON_SIZE ? 4 : 2) : 0, top = (h - (ih + gap + text)) / 2;
    if (ih) {
        lv_obj_t *o = icon_create(b, pg, i, lv_color_white(), ih);
        lv_obj_align(o, LV_ALIGN_TOP_MID, 0, top);
    }
    lv_obj_align(s_btn_name[pg][i], LV_ALIGN_TOP_MID, 0, top + ih + gap);
    lv_obj_align(s_btn_state[pg][i], LV_ALIGN_TOP_MID, 0, top + ih + gap + nh + 2);
    s_btn[pg][i] = b;
    btn_paint(pg, i);
}

/* ---- Picture cards (picture-entity): the camera/image fitted into the block, name below ---- */
static lv_obj_t *s_pic[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];        /* lv_img */
static lv_obj_t *s_pic_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_img_dsc_t s_pic_dsc[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static uint16_t *s_pic_px[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];     /* owned pixels (from ha_client) */

/* Pixel size a picture may take: its block minus the 4 px margin on each side */
static void pic_size(int pg, int i, uint16_t *w, uint16_t *h)
{
    lv_area_t blk;
    card_block(GI(pg, i), &blk);
    *w = LV_MAX(lv_area_get_width(&blk) - 2 * CARD_INSET, 1);
    *h = LV_MAX(lv_area_get_height(&blk) - 2 * CARD_INSET, 1);
}

/* Tell the network task which page is shown and how big its pictures are (LVGL lock held) */
static void pic_report(void)
{
    uint16_t w[LAYOUT_MAX_ROWS] = {0}, h[LAYOUT_MAX_ROWS] = {0};
    if (PAGE_COUNT && s_page < PAGE_COUNT)
        for (int i = 0; i < ROWS(s_page); i++)
            if (KIND(s_page, i) == LAYOUT_PICTURE && ITEM_SHOWN(s_page, i)) pic_size(s_page, i, &w[i], &h[i]);
    ha_client_show_page(PAGE_COUNT ? s_page : -1, w, h);
}

static void pic_free_all(void)
{
    for (int pg = 0; pg < LAYOUT_MAX_PAGES; pg++)
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++) {
            if (s_pic_px[pg][i]) lv_img_cache_invalidate_src(&s_pic_dsc[pg][i]);
            free(s_pic_px[pg][i]);
        }
    memset(s_pic_px, 0, sizeof(s_pic_px));
    memset(s_pic, 0, sizeof(s_pic));
    memset(s_pic_name, 0, sizeof(s_pic_name));
}

/* Picture name: one line, or two when it doesn't fit (then cut with "...") */
static void pic_name_set(lv_obj_t *n, const char *text)
{
    lv_label_set_text(n, text);
    const lv_font_t *f = lv_obj_get_style_text_font(n, 0);
    lv_obj_update_layout(lv_obj_get_parent(n));
    lv_point_t sz;
    lv_txt_get_size(&sz, text, f, 0, 0, LV_MAX(lv_obj_get_content_width(n), 1), LV_TEXT_FLAG_NONE);
    int lines = sz.y > f->line_height ? 2 : 1;
    lv_obj_set_height(n, lines * f->line_height + 8);
    lv_obj_align(n, LV_ALIGN_BOTTOM_MID, 0, 0);
}

static void create_picture(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    card_block(GI(pg, i), &blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    lv_obj_t *bg = lv_obj_create(page);   /* translucent card panel, picture clipped to it */
    lv_obj_remove_style_all(bg);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_radius(bg, 14, 0);
    lv_obj_set_style_clip_corner(bg, true, 0);
    lv_obj_set_style_bg_opa(bg, BTN_OPA, 0);
    lv_obj_set_style_bg_color(bg, COL_CARD(s_light), 0);
    lv_obj_set_size(bg, lv_area_get_width(&blk) - 2 * CARD_INSET, lv_area_get_height(&blk) - 2 * CARD_INSET);
    lv_obj_set_pos(bg, blk.x1 + CARD_INSET, blk.y1 + CARD_INSET);
    s_pic[pg][i] = lv_img_create(bg);
    lv_obj_add_flag(s_pic[pg][i], LV_OBJ_FLAG_HIDDEN);   /* until the first image arrives */
    lv_obj_center(s_pic[pg][i]);
    if (it->flags & LAYOUT_PIC_NO_NAME) return;
    lv_obj_t *n = lv_label_create(bg);   /* name on a dark strip along the bottom, like HA */
    lv_obj_set_width(n, LV_PCT(100));
    lv_obj_set_style_pad_all(n, 4, 0);
    lv_obj_set_style_bg_color(n, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(n, LV_OPA_40, 0);
    lv_obj_set_style_text_color(n, lv_color_white(), 0);
    lv_obj_set_style_text_font(n, &lv_font_latin_14, 0);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    pic_name_set(n, it->name[0] ? it->name : it->entity);
    s_pic_name[pg][i] = n;
}

/* Network task: a new picture (or NULL = drop the current one to free memory) */
static void ha_picture_changed(int page, int row, uint16_t *px, int w, int h, int zoom, const char *name)
{
    if (!lvgl_port_lock(0)) { free(px); return; }
    if (page < 0 || page >= PAGE_COUNT || row < 0 || row >= ROWS(page) || KIND(page, row) != LAYOUT_PICTURE || !s_pic[page][row]) {
        lvgl_port_unlock();
        free(px);
        return;
    }
    lv_img_dsc_t *d = &s_pic_dsc[page][row];
    uint16_t *old = s_pic_px[page][row];
    if (old) lv_img_cache_invalidate_src(d);
    if (px) {
        d->header.always_zero = 0;
        d->header.cf = LV_IMG_CF_TRUE_COLOR;
        d->header.w = w;
        d->header.h = h;
        d->data_size = (uint32_t)w * h * sizeof(lv_color_t);
        d->data = (const uint8_t *)px;
        s_pic_px[page][row] = px;
        lv_img_set_src(s_pic[page][row], d);
        lv_img_set_zoom(s_pic[page][row], zoom > 1 ? 256 * zoom : 256);   /* half-size decode */
        lv_img_set_antialias(s_pic[page][row], false);
        lv_obj_center(s_pic[page][row]);
        lv_obj_clear_flag(s_pic[page][row], LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(s_pic[page][row], LV_OBJ_FLAG_HIDDEN);
        lv_img_set_src(s_pic[page][row], NULL);
        s_pic_px[page][row] = NULL;
    }
    free(old);
    if (name && s_pic_name[page][row]) pic_name_set(s_pic_name[page][row], name);
    lvgl_port_unlock();
}

/* ---- Weather cards (weather-forecast: current weather, and the forecast below it when the
 * card has show_forecast: true and the block is tall enough) ---- */
#define FC_H    80                        /* forecast row: time, icon, high, low */
#define FC_MAX  5                         /* at most this many forecast columns */
#define FC_SIDE 12                        /* margin left and right of the forecast row */
#define FC_TOP  8                         /* the current weather sits this much lower with a forecast */
#define FC_BOTTOM 8                       /* gap below the forecast row */
#define WX_PAD TEXT_PAD                   /* side padding inside the current-weather block */
#define WX_SIDE_WIDE 14                   /* extra side margin of a full-width card in landscape */
#define FC_COLW 44                        /* narrowest forecast column: fewer columns in portrait */
typedef struct { int n; bool hourly; ha_forecast_t f[HA_FORECAST_MAX]; } wx_fc_t;
static lv_obj_t *s_fc_box[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static wx_fc_t *s_fc_data[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* last forecast (theme redraws) */
static lv_obj_t *s_wx_icon[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], *s_wx_cond[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_wx_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], *s_wx_temp[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_wx_unit[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], *s_wx_hum[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static BSP_BIG_BSS char s_wx_last[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS][24];   /* condition the icon shows */

static const struct { const char *state, *text; } WX_TEXT[] = {
    { "clear-night", "Clear, night" }, { "cloudy", "Cloudy" }, { "exceptional", "Exceptional" },
    { "fog", "Fog" }, { "hail", "Hail" }, { "lightning", "Lightning" }, { "lightning-rainy", "Lightning, rainy" },
    { "partlycloudy", "Partly cloudy" }, { "pouring", "Pouring" }, { "rainy", "Rainy" }, { "snowy", "Snowy" },
    { "snowy-rainy", "Snowy, rainy" }, { "sunny", "Sunny" }, { "windy", "Windy" }, { "windy-variant", "Windy" },
};

static lv_obj_t *wx_shape(lv_obj_t *p, int x, int y, int w, int h, uint32_t col, lv_coord_t radius)
{
    lv_obj_t *o = lv_obj_create(p);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(col), 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, LV_MAX(w, 1), LV_MAX(h, 1));
    return o;
}
#define WX_DOT(p, x, y, d, col) wx_shape(p, x, y, d, d, col, LV_RADIUS_CIRCLE)

static void wx_cloud(lv_obj_t *p, int S, int x0, int y0, int w, uint32_t col)   /* cloud of width w */
{
    WX_DOT(p, x0 + w * 12 / 100, y0 + w * 22 / 100, w * 40 / 100, col);
    WX_DOT(p, x0 + w * 32 / 100, y0, w * 56 / 100, col);
    wx_shape(p, x0, y0 + w * 34 / 100, w, w * 30 / 100, col, LV_RADIUS_CIRCLE);
    (void)S;
}

static void wx_sun(lv_obj_t *p, int x, int y, int d)
{
    uint32_t sun = s_light ? 0xF2B600 : 0xFDD93C;
    lv_obj_t *s = WX_DOT(p, x, y, d, sun);
    lv_obj_set_style_shadow_color(s, lv_color_hex(sun), 0);
    lv_obj_set_style_shadow_width(s, d / 3, 0);
    lv_obj_set_style_shadow_opa(s, LV_OPA_50, 0);
}

/* Crescent moon as an S x S 8-bit alpha image (4x4 supersampled): the disc minus a
 * second disc shifted up and to the right. Kept per size (the icon box and the forecast). */
static const lv_img_dsc_t *wx_moon(int S)
{
    static lv_img_dsc_t dsc[4];
    static int n;
    for (int i = 0; i < n; i++) if (dsc[i].header.w == S) return &dsc[i];
    lv_img_dsc_t *d = &dsc[n < 4 ? n++ : 3];
    uint8_t *px = (uint8_t *)d->data;
    px = realloc(px, S * S);
    if (!px) return d;
    float c = S / 2.0f, r = S * 0.32f, cx = c + r * 0.42f, cy = c - r * 0.30f, r2 = r * 0.86f;
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            int hit = 0;
            for (int sy = 0; sy < 4; sy++)
                for (int sx = 0; sx < 4; sx++) {
                    float fx = x + (sx + 0.5f) / 4, fy = y + (sy + 0.5f) / 4;
                    float d1 = (fx - c) * (fx - c) + (fy - c) * (fy - c);
                    float d2 = (fx - cx) * (fx - cx) + (fy - cy) * (fy - cy);
                    hit += d1 <= r * r && d2 > r2 * r2;
                }
            px[y * S + x] = (uint8_t)(hit * 255 / 16);
        }
    memset(&d->header, 0, sizeof(d->header));
    d->header.cf = LV_IMG_CF_ALPHA_8BIT;
    d->header.w = S;
    d->header.h = S;
    d->data_size = S * S;
    d->data = px;
    return d;
}

/* Draws the condition's icon into the S x S box p (made of plain shapes, no image data) */
static void wx_draw_icon(lv_obj_t *p, int S, const char *c)
{
    lv_obj_clean(p);
    uint32_t cloud = s_light ? 0x7D8790 : 0xDDE1E5, grey = s_light ? 0x5E6770 : 0xB8BDC2;   /* light: dark enough on the light background */
    uint32_t rain = s_light ? 0x1A8FD6 : 0x30B3FF, snow = s_light ? 0x3E9BD8 : 0xFFFFFF;
    bool rainy = !strcmp(c, "rainy") || !strcmp(c, "pouring") || !strcmp(c, "lightning-rainy") || !strcmp(c, "snowy-rainy");
    bool snowy = !strcmp(c, "snowy") || !strcmp(c, "snowy-rainy"), hail = !strcmp(c, "hail");
    bool bolt = !strncmp(c, "lightning", 9), fog = !strcmp(c, "fog");
    if (!strcmp(c, "sunny")) { wx_sun(p, S / 5, S / 5, S * 3 / 5); return; }
    if (!strcmp(c, "clear-night")) {      /* crescent moon (alpha bitmap, tinted) */
        lv_obj_t *m = lv_img_create(p);
        lv_img_set_src(m, wx_moon(S));
        lv_obj_set_pos(m, 0, 0);
        lv_obj_set_style_img_recolor(m, lv_color_hex(s_light ? 0xC9A400 : 0xF0E6A8), 0);
        lv_obj_set_style_img_recolor_opa(m, LV_OPA_COVER, 0);
        lv_obj_clear_flag(m, LV_OBJ_FLAG_CLICKABLE);
        return;
    }
    if (!strncmp(c, "windy", 5)) {
        wx_shape(p, S / 10, S * 3 / 10, S * 6 / 10, S / 10, grey, LV_RADIUS_CIRCLE);
        wx_shape(p, S / 10, S * 5 / 10, S * 8 / 10, S / 10, grey, LV_RADIUS_CIRCLE);
        wx_shape(p, S * 3 / 10, S * 7 / 10, S * 5 / 10, S / 10, grey, LV_RADIUS_CIRCLE);
        return;
    }
    if (!strcmp(c, "exceptional")) {
        lv_obj_t *e = WX_DOT(p, S / 6, S / 6, S * 2 / 3, 0xE53935);
        lv_obj_t *l = lv_label_create(e);
        lv_label_set_text(l, "!");
        lv_obj_set_style_text_color(l, lv_color_white(), 0);
        lv_obj_set_style_text_font(l, S >= 96 ? &lv_font_latin_36 : &lv_font_montserrat_22, 0);
        lv_obj_center(l);
        return;
    }
    if (!strcmp(c, "partlycloudy")) {
        wx_sun(p, S * 42 / 100, S * 8 / 100, S / 2);
        wx_cloud(p, S, S * 4 / 100, S * 36 / 100, S * 76 / 100, cloud);
        return;
    }
    bool below = rainy || snowy || hail || bolt || fog;   /* cloud moves up to make room */
    wx_cloud(p, S, S / 10, below ? S * 6 / 100 : S / 5, S * 8 / 10, cloud);
    int y = S * 62 / 100;
    if (fog) {
        wx_shape(p, S * 18 / 100, y + S / 20, S * 64 / 100, S / 12, grey, LV_RADIUS_CIRCLE);
        wx_shape(p, S * 18 / 100, y + S * 2 / 10, S * 64 / 100, S / 12, grey, LV_RADIUS_CIRCLE);
        return;
    }
    if (bolt) {
        lv_obj_t *b = lv_label_create(p);
        lv_label_set_text(b, LV_SYMBOL_CHARGE);
        lv_obj_set_style_text_color(b, lv_color_hex(0xFDD93C), 0);
        lv_obj_set_style_text_font(b, S >= 96 ? &lv_font_latin_36 : S >= 44 ? &lv_font_latin_20 : &lv_font_latin_16, 0);
        lv_obj_set_pos(b, S * 42 / 100, y - S / 20);
    }
    int n = !strcmp(c, "pouring") ? 5 : 3, dw = LV_MAX(S / 16, 2);
    for (int k = 0; k < n; k++) {
        int x = S * 22 / 100 + k * (S * 56 / 100) / (n - 1) - dw / 2;
        if (bolt && k == 1) continue;     /* the bolt sits in the middle */
        bool flake = snowy && (!rainy || k % 2 == 0);
        if (hail) WX_DOT(p, x - dw / 2, y + S / 10 + (k % 2) * S / 10, dw * 2, s_light ? 0x6F8BA3 : 0xFFFFFF);
        else if (flake) WX_DOT(p, x - dw / 2, y + S / 10 + (k % 2) * S / 10, dw * 2, snow);
        else if (rainy) wx_shape(p, x, y + S / 12 + (k % 2) * S / 12, dw, S / 5, rain, LV_RADIUS_CIRCLE);
    }
}

#define WX_BIG (-2)                       /* bg user data of a card in the big layout */
static wx_geom_t s_wx_geom[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static const lv_font_t *const WX_CLOCK[WX_CLOCK_N] = {
    &lv_font_clock_24, &lv_font_clock_28, &lv_font_clock_32, &lv_font_clock_36, &lv_font_clock_40,
    &lv_font_clock_44, &lv_font_clock_48, &lv_font_clock_56, &lv_font_clock_64, &lv_font_clock_72,
};

/* Width of the widest likely temperature in each clock font, for wx_layout */
static const int *wx_digit_w(void)
{
    static int dw[WX_CLOCK_N];
    if (!dw[0])
        for (int k = 0; k < WX_CLOCK_N; k++) {
            lv_point_t sz;
            lv_txt_get_size(&sz, "-88.8", WX_CLOCK[k], 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            dw[k] = sz.x;
        }
    return dw;
}

static int wx_str_w(const char *txt, const lv_font_t *f)
{
    lv_point_t sz;
    lv_txt_get_size(&sz, txt, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x;
}
#define wx_text_w(l) wx_str_w(lv_label_get_text(l), lv_obj_get_style_text_font(l, 0))

/* The condition's display text ("Partly cloudy"); the label itself may hold a "..." cut */
static const char *wx_cond_text(const char *cond)
{
    for (size_t k = 0; k < sizeof(WX_TEXT) / sizeof(WX_TEXT[0]); k++)
        if (!strcmp(cond, WX_TEXT[k].state)) return WX_TEXT[k].text;
    return cond[0] ? cond : "Unavailable";
}

/* Big layout: icon and temperature (humidity under it) centred as a pair, the condition on
 * its own line below in a large font */
static void wx_place_big(int pg, int i, int w, int h)
{
    const wx_geom_t *g = &s_wx_geom[pg][i];
    lv_obj_t *ic = s_wx_icon[pg][i], *t = s_wx_temp[pg][i], *u = s_wx_unit[pg][i];
    lv_obj_t *c = s_wx_cond[pg][i], *hm = s_wx_hum[pg][i];
    int S = g->icon, top = g->show_name ? 26 : 0;
    int tw = wx_text_w(t), uw = wx_text_w(u), th = lv_font_get_line_height(lv_obj_get_style_text_font(t, 0));
    int hw = lv_label_get_text(hm)[0] ? wx_text_w(hm) : 0, hh = hw ? lv_font_get_line_height(lv_obj_get_style_text_font(hm, 0)) : 0;
    int ch = lv_font_get_line_height(lv_obj_get_style_text_font(c, 0));
    /* name, icon row and condition as one block, centred in the area */
    int row = LV_MAX(S, th + hh), y0 = LV_MAX((h - (top + row + 2 + ch)) / 2, 0);
    lv_obj_set_pos(s_wx_name[pg][i], WX_PAD, y0);
    y0 += top;
    int col_w = LV_MAX(tw + 3 + uw, hw);
    int x = LV_MAX((w - (S + 12 + col_w)) / 2, 0), ty = y0 + (row - th - hh) / 2;
    lv_obj_set_pos(ic, x, y0 + (row - S) / 2);
    lv_obj_set_pos(t, x + S + 12, ty);
    lv_obj_set_pos(u, x + S + 12 + tw + 3, ty + th / 8);
    lv_obj_set_pos(hm, x + S + 12, ty + th);
    lv_obj_set_pos(c, WX_PAD, y0 + row - 6);   /* tucked up under the row */
}

static void wx_place(int pg, int i);

static void create_weather(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk) - 2 * CARD_INSET, h = lv_area_get_height(&blk) - 2 * CARD_INSET;
    int side = s_landscape && w >= SCR_W - 2 * CARD_INSET ? WX_SIDE_WIDE : 0;   /* full-width card: more room at the sides */
    /* the current weather on top sits closer to the sides than the forecast row: 60 % */
    int side_t = side * 6 / 10, w_t = w - 2 * side_t;
    w -= 2 * side;
    s_fc_box[pg][i] = NULL;
    bool fc_on = s_layout.pages[pg].items[i].flags & LAYOUT_WX_FORECAST;
    const wx_geom_t g = s_wx_geom[pg][i] = wx_layout(w, h, fc_on, wx_digit_w());   /* big layout on large blocks */
    int fch = g.big ? g.fc_h : FC_H;
    if (fc_on && (g.big || h - FC_H - FC_BOTTOM - FC_TOP >= (w < 240 ? 100 : 64))) {
        h -= fch + FC_BOTTOM + FC_TOP;    /* current weather on top (moved down a little), forecast row below */
        lv_obj_t *fb = lv_obj_create(page);
        lv_obj_remove_style_all(fb);
        lv_obj_clear_flag(fb, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(fb, w, fch);
        lv_obj_set_pos(fb, blk.x1 + side + CARD_INSET, blk.y1 + CARD_INSET + FC_TOP + h);
        s_fc_box[pg][i] = fb;
        blk.y1 += FC_TOP;
    }
    lv_obj_t *bg = lv_obj_create(page);   /* invisible container, no card background */
    lv_obj_remove_style_all(bg);
    lv_obj_clear_flag(bg, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    w = w_t;
    lv_obj_set_size(bg, w, h);
    lv_obj_set_pos(bg, blk.x1 + side_t + CARD_INSET, blk.y1 + CARD_INSET);
    lv_color_t fg = COL_MAIN(s_light), sec = COL_SEC(s_light);
    bool stacked = w < 240 && h >= 96;    /* portrait: icon + temperature on top, text below */
    int S = g.big ? g.icon : stacked ? LV_MIN(52, h / 2) : LV_MIN(52, h - 16), pad = WX_PAD;

    lv_obj_t *ic = lv_obj_create(bg);
    lv_obj_remove_style_all(ic);
    lv_obj_clear_flag(ic, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(ic, S, S);

    lv_obj_t *t = lv_label_create(bg), *u = lv_label_create(bg), *hm = lv_label_create(bg);
    lv_label_set_text(t, "--");
    lv_label_set_text(u, "");
    lv_label_set_text(hm, "");
    lv_obj_set_style_text_font(t, &lv_font_latin_28, 0);
    lv_obj_set_style_text_font(u, &lv_font_latin_16, 0);
    lv_obj_set_style_text_font(hm, &lv_font_montserrat_14, 0);   /* has the drop symbol */
    lv_obj_set_style_text_color(t, fg, 0);
    lv_obj_set_style_text_color(u, sec, 0);
    lv_obj_set_style_text_color(hm, sec, 0);

    lv_obj_t *c = lv_label_create(bg), *n = lv_label_create(bg);
    lv_label_set_text(c, "");
    lv_label_set_text(n, s_layout.pages[pg].items[i].name[0] ? s_layout.pages[pg].items[i].name : s_layout.pages[pg].items[i].entity);
    lv_obj_set_style_text_font(c, &lv_font_latin_22, 0);
    lv_obj_set_style_text_font(n, &lv_font_latin_14, 0);
    lv_obj_set_style_text_color(c, fg, 0);
    lv_obj_set_style_text_color(n, sec, 0);
    lv_label_set_long_mode(c, LV_LABEL_LONG_DOT);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);

    if (g.big) {                          /* huge icon + temperature, condition and humidity below */
        lv_obj_set_style_text_font(t, WX_CLOCK[g.temp_font], 0);
        lv_obj_set_style_text_font(u, g.temp_font >= 6 ? &lv_font_latin_28 : &lv_font_latin_22, 0);
        lv_obj_set_style_text_font(hm, &lv_font_latin_22, 0);   /* drop symbol via the fallback */
        lv_obj_set_style_text_font(c, g.cond_h >= 36 ? &lv_font_latin_28 : &lv_font_latin_22, 0);
        lv_obj_set_width(c, w - 2 * pad);
        lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(n, &lv_font_latin_22, 0);
        lv_obj_set_width(n, w - 2 * pad);
        lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
        if (!g.show_name) lv_obj_add_flag(n, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_user_data(bg, (void *)(intptr_t)WX_BIG);
    } else if (stacked) {
        int top = (h - S - 8 - 26 - 18) / 2;   /* icon row, condition, name: centred */
        if (top < 4) top = 4;
        lv_obj_set_pos(ic, pad - 4, top);
        lv_obj_set_width(c, w - 2 * pad);
        lv_obj_set_width(n, w - 2 * pad);
        lv_obj_set_pos(c, pad, top + S + 6);
        lv_obj_set_pos(n, pad, top + S + 6 + 26);
        lv_obj_set_user_data(bg, (void *)(intptr_t)top);
    } else {
        lv_obj_set_pos(ic, pad - 2, (h - S) / 2);
        int tx = pad + S + 8, tw = w - tx - pad - 90;   /* temperature takes about 90 px */
        lv_obj_set_width(c, LV_MAX(tw, 20));
        lv_obj_set_width(n, LV_MAX(tw, 20));
        lv_obj_set_pos(c, tx, h / 2 - 25);
        lv_obj_set_pos(n, tx, h / 2 + 1);
        lv_obj_set_user_data(bg, (void *)(intptr_t)-1);
    }
    s_wx_icon[pg][i] = ic; s_wx_cond[pg][i] = c; s_wx_name[pg][i] = n;
    s_wx_temp[pg][i] = t; s_wx_unit[pg][i] = u; s_wx_hum[pg][i] = hm;
    s_wx_last[pg][i][0] = 0;
    if (g.big) wx_place(pg, i);
}

/* Temperature (number + unit) and humidity, right-aligned */
static void wx_place(int pg, int i)
{
    lv_obj_t *t = s_wx_temp[pg][i], *u = s_wx_unit[pg][i], *hm = s_wx_hum[pg][i], *bg = lv_obj_get_parent(t);
    lv_obj_update_layout(bg);
    int w = lv_obj_get_width(bg), h = lv_obj_get_height(bg), pad = WX_PAD;
    int top = (int)(intptr_t)lv_obj_get_user_data(bg);
    if (top == WX_BIG) { wx_place_big(pg, i, w, h); return; }
    if (top >= 0) {                       /* stacked: centre icon, condition and name (1-2 lines) */
        lv_obj_t *ic = s_wx_icon[pg][i], *c = s_wx_cond[pg][i], *n = s_wx_name[pg][i];
        int S = lv_obj_get_height(ic), ch = lv_obj_get_height(c), nh = lv_obj_get_height(n);
        top = LV_MAX((h - (S + 6 + ch + nh)) / 2, 0);
        lv_obj_set_y(ic, top);
        lv_obj_set_y(c, top + S + 6);
        lv_obj_set_y(n, top + S + 6 + ch);
    }
    int tw = lv_obj_get_width(t), uw = lv_obj_get_width(u), th = lv_obj_get_height(t);
    int y = top >= 0 ? top + 2 : h / 2 - th + 4;
    lv_obj_set_pos(u, w - pad - uw, y + 3);
    lv_obj_set_pos(t, w - pad - uw - 3 - tw, y);
    lv_obj_set_pos(hm, w - pad - lv_obj_get_width(hm), y + th + 1);
    if (top < 0) {                        /* side by side: condition and name get all the room
                                           * left of the temperature/humidity, not a fixed guess */
        lv_obj_t *c = s_wx_cond[pg][i], *n = s_wx_name[pg][i];
        int tx = lv_obj_get_x(c);
        int right = LV_MIN(w - pad - uw - 3 - tw, w - pad - lv_obj_get_width(hm)) - 8;
        lv_obj_set_width(c, LV_MAX(right - tx, 20));
        lv_obj_set_width(n, LV_MAX(right - tx, 20));
    }
}

/* "21.6" -> "22" (issue #127: decimals take room); non-numbers stay as they are */
static void wx_round(const char *in, char *out, size_t n)
{
    char *end;
    float v = strtof(in, &end);
    if (end == in) snprintf(out, n, "%s", in);
    else snprintf(out, n, "%d", (int)lroundf(v));
}

static void ha_weather_changed(int page, int row, const char *cond, const char *temp, const char *unit,
                               const char *hum, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page < 0 || page >= PAGE_COUNT || row < 0 || row >= ROWS(page) || KIND(page, row) != LAYOUT_WEATHER || !s_wx_temp[page][row]) {
        lvgl_port_unlock();
        return;
    }
    const char *text = wx_cond_text(cond);
    lv_label_set_text(s_wx_cond[page][row], text);
    saver_weather(page * LAYOUT_MAX_ROWS + row, text, temp, unit);
    if (name) lv_label_set_text(s_wx_name[page][row], name);
    char t[16];
    wx_round(temp, t, sizeof t);          /* whole degrees (issue #127) */
    lv_label_set_text(s_wx_temp[page][row], t[0] ? t : "--");
    /* a live update can come without temperature_unit: keep the last one, else assume °C */
    if (unit[0]) lv_label_set_text(s_wx_unit[page][row], unit);
    else if (!lv_label_get_text(s_wx_unit[page][row])[0]) lv_label_set_text(s_wx_unit[page][row], "°C");
    if (hum[0]) lv_label_set_text_fmt(s_wx_hum[page][row], LV_SYMBOL_TINT " %s%%", hum);   /* drop */
    else lv_label_set_text(s_wx_hum[page][row], "");
    if (strcmp(s_wx_last[page][row], cond)) {
        snprintf(s_wx_last[page][row], sizeof(s_wx_last[page][row]), "%s", cond);
        wx_draw_icon(s_wx_icon[page][row], lv_obj_get_width(s_wx_icon[page][row]), cond);
    }
    wx_place(page, row);
    lvgl_port_unlock();
}

/* Forecast columns: as many as fit (at least FC_COLW wide each), drawn from s_fc_data */

static void wx_draw_forecast(int pg, int i)
{
    lv_obj_t *fb = s_fc_box[pg][i];
    const wx_fc_t *d = s_fc_data[pg][i];
    if (!fb) return;
    lv_obj_clean(fb);
    if (!d || d->n <= 0) return;
    const wx_geom_t *g = &s_wx_geom[pg][i];
    /* rows: day/time at the top, low at the bottom, high above it, the icon centred in between */
    static const lv_font_t *const DAY[] = { &lv_font_latin_16, &lv_font_latin_22, &lv_font_latin_28 };
    static const lv_font_t *const LO[] = { &lv_font_latin_12, &lv_font_latin_16, &lv_font_latin_22 };
    static const lv_font_t *const HI[] = { &lv_font_latin_22, &lv_font_latin_28, &lv_font_latin_36 };
    int tier = g->big ? g->fc_big_text : 0;
    const lv_font_t *f_day = DAY[tier], *f_hi = HI[tier], *f_lo = LO[tier];
    int colw = FC_COLW;
    {                                     /* wide enough for the icon, "-88°" and "88:88" */
        lv_point_t a, b;
        lv_txt_get_size(&a, "-88°", f_hi, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        lv_txt_get_size(&b, "88:88", f_day, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        colw = LV_MAX(LV_MAX(g->big ? g->fc_colw : 0, FC_COLW), LV_MAX(a.x, b.x) + 8);
    }
    int w = lv_obj_get_width(fb) - 2 * FC_SIDE, cols = LV_MIN(LV_MIN(d->n, FC_MAX), LV_MAX(w / colw, 1)), cw = w / cols;
    lv_color_t fg = COL_MAIN(s_light), sec = COL_SEC(s_light);
    /* bottom up: low, high above it, the icon in what's left under the day/time */
    int fh = lv_obj_get_height(fb), dh = lv_font_get_line_height(f_day);
    int y_lo = fh - lv_font_get_line_height(f_lo);
    int y_hi = y_lo - lv_font_get_line_height(f_hi) + 2;
    int ics = LV_MIN(g->big ? g->fc_icon : 26, y_hi - dh - 2) & ~1;
    int y_icon = dh + (y_hi - dh - ics) / 2;
    for (int k = 0; k < cols; k++) {
        const ha_forecast_t *f = &d->f[k];
        int x = FC_SIDE + k * cw;
        char tl[12];
        time_t tt = (time_t)f->t;
        struct tm tm;
        localtime_r(&tt, &tm);
        strftime(tl, sizeof(tl), d->hourly ? "%H:%M" : "%a", &tm);
        lv_obj_t *l = lv_label_create(fb);
        lv_label_set_text(l, tl);
        lv_obj_set_style_text_font(l, f_day, 0);
        lv_obj_set_style_text_color(l, sec, 0);
        lv_obj_set_width(l, cw);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(l, x, 0);
        lv_obj_t *ic = lv_obj_create(fb);
        lv_obj_remove_style_all(ic);
        lv_obj_clear_flag(ic, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_size(ic, ics, ics);
        lv_obj_set_pos(ic, x + (cw - ics) / 2, y_icon);
        wx_draw_icon(ic, ics, f->cond);
        lv_obj_t *hi = lv_label_create(fb), *lo = lv_label_create(fb);
        char t[16];
        wx_round(f->hi, t, sizeof t);
        lv_label_set_text_fmt(hi, "%s°", t[0] ? t : "--");
        wx_round(f->lo, t, sizeof t);
        if (t[0]) lv_label_set_text_fmt(lo, "%s°", t);
        else lv_label_set_text(lo, "");
        lv_obj_set_style_text_font(hi, f_hi, 0);
        lv_obj_set_style_text_font(lo, f_lo, 0);
        lv_obj_set_style_text_color(hi, fg, 0);
        lv_obj_set_style_text_color(lo, sec, 0);
        lv_obj_t *t2[] = { hi, lo };
        for (int m = 0; m < 2; m++) {
            lv_obj_set_width(t2[m], cw);
            lv_obj_set_style_text_align(t2[m], LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_long_mode(t2[m], LV_LABEL_LONG_CLIP);
        }
        lv_obj_set_pos(hi, x, y_hi);
        lv_obj_set_pos(lo, x, y_lo);
    }
}

static void ha_forecast_changed(int page, int row, const ha_forecast_t *f, int n, bool hourly)
{
    if (!lvgl_port_lock(0)) return;
    if (page < 0 || page >= PAGE_COUNT || row < 0 || row >= ROWS(page) || KIND(page, row) != LAYOUT_WEATHER || !s_fc_box[page][row]) {
        lvgl_port_unlock();
        return;
    }
    wx_fc_t *d = s_fc_data[page][row];
    if (!d) d = s_fc_data[page][row] = malloc(sizeof(*d));
    if (d) {
        d->n = LV_MIN(n, HA_FORECAST_MAX);
        d->hourly = hourly;
        memcpy(d->f, f, d->n * sizeof(*f));
        wx_draw_forecast(page, row);
    }
    lvgl_port_unlock();
}

/* ---- Calendar cards, by the card's initial_view like HA: day = today's events, list = the
 * next 7 days' events under day headings, month = a month grid with the days that have
 * events marked. The heading is the card's title, else the date (month: the month) ---- */
#define CAL_SIDE  12                      /* margin left and right */
#define CAL_TOP   8
typedef struct { int n; uint32_t mask; int64_t month; cal_event_t ev[CAL_MAX_EVENTS]; } cal_data_t;
static lv_obj_t *s_cal_box[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static cal_data_t *s_cal_data[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* last events (theme redraws) */

static void create_calendar(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    lv_obj_t *b = lv_obj_create(page);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, lv_area_get_width(&blk) - 2 * CARD_INSET - 2 * CAL_SIDE, lv_area_get_height(&blk) - 2 * CARD_INSET - 2 * CAL_TOP);
    lv_obj_set_pos(b, blk.x1 + CARD_INSET + CAL_SIDE, blk.y1 + CARD_INSET + CAL_TOP);
    s_cal_box[pg][i] = b;
}

static lv_obj_t *cal_label(lv_obj_t *b, const char *text, const lv_font_t *f, lv_color_t col, int x, int y, int w)
{
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, col, 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);   /* fixed one-line height: shortens with "..." */
    lv_obj_set_size(l, LV_MAX(w, 10), f->line_height);
    lv_obj_set_pos(l, x, y);
    lv_label_set_text(l, text);
    return l;
}

/* text cut to fit w on one line, mid-word if need be, with "..." */
static void cal_fit(const char *t, const lv_font_t *f, int w, char *out, size_t n)
{
    lv_point_t sz;
    lv_txt_get_size(&sz, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (sz.x <= w) { snprintf(out, n, "%s", t); return; }
    lv_txt_get_size(&sz, "...", f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    int room = w - sz.x, x = 0;
    size_t k = 0;
    while (t[k] && k + 4 < n) {
        size_t c = 1;                     /* one UTF-8 character */
        while (t[k + c] && ((unsigned char)t[k + c] & 0xC0) == 0x80) c++;
        uint32_t letter = _lv_txt_encoded_next(t, &(uint32_t){ k });
        int cw = lv_font_get_glyph_width(f, letter, 0);
        if (x + cw > room) break;
        x += cw;
        k += c;
    }
    while (k > 0 && t[k - 1] == ' ') k--;
    snprintf(out, n, "%.*s...", (int)k, t);
}

static int cal_day(time_t t)              /* ordered, unique per local day */
{
    struct tm tm;
    localtime_r(&t, &tm);
    return (tm.tm_year + 1900) * 400 + tm.tm_yday;
}

/* time "13:00" / "All day" / "until 09:00" (from an earlier day), duration "1h", "1h30",
 * "45m", "2d" or "" */
static void cal_range(const cal_event_t *e, int day, char *tl, size_t tn, char *dl, size_t dn)
{
    dl[0] = 0;
    if (e->all_day) { snprintf(tl, tn, "All day"); return; }
    time_t s = (time_t)e->start, t = (time_t)e->end;
    struct tm tm;
    if (cal_day(s) != day) {
        char z[8];
        localtime_r(&t, &tm); strftime(z, sizeof(z), "%H:%M", &tm);
        snprintf(tl, tn, "until %s", z);
        return;
    }
    localtime_r(&s, &tm); strftime(tl, tn, "%H:%M", &tm);
    long m = e->end > e->start ? (long)(e->end - e->start) / 60 : 0;
    if (m <= 0) return;
    if (m >= 1440 && m % 1440 == 0) snprintf(dl, dn, "%ldd", m / 1440);
    else if (m < 60) snprintf(dl, dn, "%ldm", m);
    else if (m % 60 == 0) snprintf(dl, dn, "%ldh", m / 60);
    else snprintf(dl, dn, "%ldh%02ld", m / 60, m % 60);
}

static void cal_draw_month(lv_obj_t *b, const cal_data_t *d, int y, int w, int h)
{
    lv_color_t fg = COL_MAIN(s_light), sec = COL_SEC(s_light), acc = COL_ACCENT(s_light);
    const lv_font_t *f = &lv_font_latin_12;
    time_t m = d ? (time_t)d->month : time(NULL);
    struct tm tm;
    localtime_r(&m, &tm);
    tm.tm_mday = 1; tm.tm_hour = 12; tm.tm_isdst = -1;
    mktime(&tm);
    int lead = (tm.tm_wday + 6) % 7;      /* weeks start on Monday */
    int mon = tm.tm_mon, days = 0;
    for (; days < 31; days++) {
        struct tm t2 = tm;
        t2.tm_mday = days + 1; t2.tm_isdst = -1;
        mktime(&t2);
        if (t2.tm_mon != mon) break;
    }
    time_t now = time(NULL);
    struct tm nt;
    localtime_r(&now, &nt);
    int today = nt.tm_mon == mon && nt.tm_year == tm.tm_year ? nt.tm_mday : 0;
    int rows = (lead + days + 6) / 7, cw = w / 7;
    static const char *const wd[7] = { "Mo", "Tu", "We", "Th", "Fr", "Sa", "Su" };
    for (int c = 0; c < 7; c++) {
        lv_obj_t *l = cal_label(b, wd[c], f, sec, c * cw, y, cw);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    }
    y += f->line_height + 2;
    int rh = LV_MIN((h - y) / LV_MAX(rows, 1), 40);
    if (rh < f->line_height) return;
    for (int k = 0; k < days; k++) {
        int c = (lead + k) % 7, r = (lead + k) / 7, cx = c * cw, cy = y + r * rh;
        bool is_today = k + 1 == today;
        if (is_today) {
            lv_obj_t *o = lv_obj_create(b);
            lv_obj_remove_style_all(o);
            int dsz = LV_MIN(LV_MIN(cw, rh) - 2, f->line_height + 8);
            lv_obj_set_size(o, dsz, dsz);
            lv_obj_set_pos(o, cx + (cw - dsz) / 2, cy + (f->line_height - dsz) / 2 + 1);
            lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(o, acc, 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        }
        char num[4];
        snprintf(num, sizeof(num), "%d", k + 1);
        lv_obj_t *l = cal_label(b, num, f, is_today ? lv_color_white() : fg, cx, cy, cw);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        if (d && (d->mask >> k & 1) && rh >= f->line_height + 6) {   /* a dot under days with events */
            lv_obj_t *o = lv_obj_create(b);
            lv_obj_remove_style_all(o);
            lv_obj_set_size(o, 5, 5);
            lv_obj_set_pos(o, cx + (cw - 5) / 2, cy + f->line_height + 3);
            lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(o, lv_color_hex(0xB388FF), 0);
            lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        }
    }
}

static void cal_draw(int pg, int i)
{
    lv_obj_t *b = s_cal_box[pg][i];
    const cal_data_t *d = s_cal_data[pg][i];
    if (!b) return;
    lv_obj_clean(b);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    int view = it->flags & LAYOUT_CAL_SPAN;
    lv_color_t fg = COL_MAIN(s_light), sec = COL_SEC(s_light);
    int w = lv_obj_get_width(b), h = lv_obj_get_height(b), y = 0;
    const lv_font_t *tf = &lv_font_latin_22, *hf = &lv_font_latin_14, *ef = &lv_font_latin_22;
    char head[32];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    if (it->name[0]) snprintf(head, sizeof(head), "%s", it->name);
    else strftime(head, sizeof(head), view == LAYOUT_CAL_MONTH ? "%B %Y" : "%d %B %Y", &tm);
    if (!it->name[0] && head[0] == '0') memmove(head, head + 1, strlen(head));   /* "2 November" */
    cal_label(b, head, tf, fg, 0, y, w);
    y += tf->line_height + 6;
    if (view == LAYOUT_CAL_MONTH) { cal_draw_month(b, d, y, w, h); return; }
    if (!d) return;                       /* nothing read yet */
    if (d->n == 0) { cal_label(b, view == LAYOUT_CAL_DAY ? "No events today" : "No events", ef, sec, 0, y, w); return; }
    int today = cal_day(now), last = -1, timew = 0;
    for (int k = 0; k < d->n; k++) {      /* one time column for all rows: the titles line up */
        char tl[24], dl[12];
        const cal_event_t *e = &d->ev[k];
        cal_range(e, e->start < now ? today : cal_day((time_t)e->start), tl, sizeof(tl), dl, sizeof(dl));
        lv_point_t ts;
        lv_txt_get_size(&ts, tl, ef, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        timew = LV_MAX(timew, ts.x);
    }
    for (int k = 0; k < d->n; k++) {
        const cal_event_t *e = &d->ev[k];
        int day = e->start < now ? today : cal_day((time_t)e->start);
        if (view == LAYOUT_CAL_WEEK && day != last) {   /* "SUNDAY 22" */
            if (y + hf->line_height + ef->line_height > h) break;
            char dl[24];
            time_t tt = day == today ? now : (time_t)e->start;
            struct tm dt;
            localtime_r(&tt, &dt);
            strftime(dl, sizeof(dl), "%A %d", &dt);
            for (char *c = dl; *c; c++) if (*c >= 'a' && *c <= 'z') *c -= 32;
            cal_label(b, dl, hf, sec, 0, y + 2, w);
            y += hf->line_height + 4;
            last = day;
        }
        if (y + ef->line_height > h) break;
        char tl[24], dl[12];
        cal_range(e, day, tl, sizeof(tl), dl, sizeof(dl));
        lv_point_t ds;
        lv_txt_get_size(&ds, dl, ef, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        int dot = 20, tx = dot + 8 + timew + 10, dw = dl[0] ? ds.x + 10 : 0, sw = LV_MAX(w - tx - dw, 40);
        lv_obj_t *o = lv_obj_create(b);      /* the calendar's colour, as in HA */
        lv_obj_remove_style_all(o);
        lv_obj_set_size(o, dot, dot);
        lv_obj_set_pos(o, 0, y + (ef->line_height - dot) / 2);
        lv_obj_set_style_radius(o, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(o, lv_color_hex(e->color), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
        cal_label(b, tl, ef, sec, dot + 8, y, timew + 10);
        if (dl[0]) {                          /* duration, right-aligned on the first line */
            lv_obj_t *dlab = cal_label(b, dl, ef, sec, w - ds.x, y, ds.x);
            lv_obj_set_style_text_align(dlab, LV_TEXT_ALIGN_RIGHT, 0);
        }
        /* the title: as much as fits beside the duration, the rest on a second line that also
         * uses the room below the duration (if there is room), then "..." */
        uint32_t cut = _lv_txt_get_next_line(e->summary, ef, 0, sw, NULL, LV_TEXT_FLAG_NONE);
        const char *rest = e->summary + cut;
        while (*rest == ' ') rest++;
        bool two = *rest && y + 2 * ef->line_height <= h;
        char fit[CAL_SUMMARY_LEN + 4];
        if (!two) {
            cal_fit(e->summary, ef, sw, fit, sizeof(fit));
            cal_label(b, fit, ef, fg, tx, y, sw);
            y += ef->line_height + 6;
            continue;
        }
        char first[CAL_SUMMARY_LEN];
        snprintf(first, sizeof(first), "%.*s", (int)cut, e->summary);
        for (int n = strlen(first); n > 0 && first[n - 1] == ' '; n--) first[n - 1] = 0;
        cal_label(b, first, ef, fg, tx, y, sw);
        cal_fit(rest, ef, w - tx, fit, sizeof(fit));
        cal_label(b, fit, ef, fg, tx, y + ef->line_height, w - tx);
        y += 2 * ef->line_height + 6;
    }
}

static void ha_calendar_changed(int page, int row, const cal_event_t *ev, int n, uint32_t mask, int64_t month)
{
    if (!lvgl_port_lock(0)) return;
    if (page < 0 || page >= PAGE_COUNT || row < 0 || row >= ROWS(page) || KIND(page, row) != LAYOUT_CALENDAR || !s_cal_box[page][row]) {
        lvgl_port_unlock();
        return;
    }
    cal_data_t *d = s_cal_data[page][row];
    if (!d) d = s_cal_data[page][row] = malloc(sizeof(*d));
    if (d) {
        d->n = LV_MIN(LV_MAX(n, 0), CAL_MAX_EVENTS);
        d->mask = mask;
        d->month = month;
        memcpy(d->ev, ev, d->n * sizeof(*ev));
        cal_draw(page, row);
        saver_calendar(page * LAYOUT_MAX_ROWS + row, d->ev, d->n);
    }
    lvgl_port_unlock();
}

/* ---- todo-list cards (issue #55): the title (if any), then one row per item, open ones
 * first, as many as fit. A tap checks / unchecks it at once and tells HA. ---- */
typedef struct { int n; ha_todo_item_t it[HA_TODO_MAX]; } todo_data_t;
static lv_obj_t *s_todo_box[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static todo_data_t *s_todo_data[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
#define TODO_ROW_H 30

static void todo_draw(int pg, int i);

/* A tap on the main screen (from edge_swipe_cb, so swipes still page): the item under the
 * finger is checked / unchecked at once and HA told. The rows aren't clickable themselves,
 * or they would take the press and the page couldn't be swiped. */
static bool todo_tap(lv_point_t p)
{
    int pg = s_page;
    if (pg >= PAGE_COUNT) return false;
    for (int i = 0; i < ROWS(pg); i++) {
        lv_obj_t *b = s_todo_box[pg][i];
        todo_data_t *d = s_todo_data[pg][i];
        if (KIND(pg, i) != LAYOUT_TODO || !b || !d) continue;
        for (uint32_t c = 0; c < lv_obj_get_child_cnt(b); c++) {
            lv_obj_t *row = lv_obj_get_child(b, c);
            int k = (int)(intptr_t)lv_obj_get_user_data(row) - 1;   /* 0: not an item row */
            if (k < 0 || k >= d->n) continue;
            lv_area_t a;
            lv_obj_get_coords(row, &a);
            if (p.x < a.x1 || p.x > a.x2 || p.y < a.y1 || p.y > a.y2) continue;
            d->it[k].done = !d->it[k].done;   /* at once; HA's list comes back after the update */
            ha_client_todo_set(pg, i, d->it[k].uid, d->it[k].done);
            todo_draw(pg, i);
            return true;
        }
    }
    return false;
}

static void create_todo(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    lv_obj_t *b = lv_obj_create(page);
    lv_obj_remove_style_all(b);
    lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(b, lv_area_get_width(&blk) - 2 * CARD_INSET - 2 * CAL_SIDE, lv_area_get_height(&blk) - 2 * CARD_INSET - 2 * CAL_TOP);
    lv_obj_set_pos(b, blk.x1 + CARD_INSET + CAL_SIDE, blk.y1 + CARD_INSET + CAL_TOP);
    s_todo_box[pg][i] = b;
}

static void todo_draw(int pg, int i)
{
    lv_obj_t *b = s_todo_box[pg][i];
    if (!b) return;
    lv_obj_clean(b);
    const todo_data_t *d = s_todo_data[pg][i];
    const layout_item_t *li = &s_layout.pages[pg].items[i];
    lv_color_t fg = COL_MAIN(s_light), sec = COL_SEC(s_light), acc = lv_color_hex(0x03A9F4);
    int w = lv_obj_get_style_width(b, 0), h = lv_obj_get_style_height(b, 0), y = 0;
    if (li->name[0]) { cal_label(b, li->name, &lv_font_latin_16, fg, 0, 0, w); y = lv_font_latin_16.line_height + 6; }
    if (!d) return;
    if (!d->n) { cal_label(b, "Nothing to do", &lv_font_latin_14, sec, 0, y, w); return; }
    int fit = (h - y) / TODO_ROW_H;
    for (int k = 0; k < d->n && k < fit; k++) {
        const ha_todo_item_t *t = &d->it[k];
        bool last = k == fit - 1 && d->n > fit;   /* no room for the rest: say how many */
        if (last) {
            char more[24];
            snprintf(more, sizeof(more), "+ %d more", d->n - k);
            cal_label(b, more, &lv_font_latin_14, sec, 0, y + 6, w);
            break;
        }
        lv_obj_t *row = lv_obj_create(b);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, w, TODO_ROW_H);
        lv_obj_set_pos(row, 0, y);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);   /* taps: todo_tap */
        lv_obj_set_user_data(row, (void *)(intptr_t)(k + 1));
        lv_obj_t *box = lv_obj_create(row);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, 18, 18);
        lv_obj_align(box, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_set_style_radius(box, 3, 0);
        lv_obj_set_style_border_width(box, 2, 0);
        lv_obj_set_style_border_color(box, t->done ? acc : sec, 0);
        lv_obj_clear_flag(box, LV_OBJ_FLAG_CLICKABLE);
        if (t->done) {
            lv_obj_set_style_bg_color(box, acc, 0);
            lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
            lv_obj_t *ok = lv_label_create(box);
            lv_obj_set_style_text_font(ok, &lv_font_latin_12, 0);
            lv_obj_set_style_text_color(ok, lv_color_white(), 0);
            lv_label_set_text(ok, LV_SYMBOL_OK);
            lv_obj_center(ok);
        }
        lv_obj_t *l = cal_label(row, t->summary, &lv_font_latin_16, t->done ? sec : fg, 28, 0, w - 28);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 28, 0);
        lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE);
        if (t->done) lv_obj_set_style_text_decor(l, LV_TEXT_DECOR_STRIKETHROUGH, 0);
        y += TODO_ROW_H;
    }
}

/* Network task: the list's items */
static void ha_todo_changed(int page, int row, const ha_todo_item_t *items, int n)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_TODO && s_todo_box[page][row]) {
        todo_data_t *d = s_todo_data[page][row];
        if (!d) d = s_todo_data[page][row] = malloc(sizeof(*d));
        if (d) {
            d->n = LV_MIN(LV_MAX(n, 0), HA_TODO_MAX);
            memcpy(d->it, items, d->n * sizeof(*items));
            todo_draw(page, row);
        }
    }
    lvgl_port_unlock();
}

/* ---- Gauge cards: the value on a half-circle arc, like HA's gauge card ---- */
static lv_obj_t *s_gz_arc[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], *s_gz_val[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_obj_t *s_gz_unit[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], *s_gz_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];
static lv_coord_t s_gz_cx[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], s_gz_flat[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* flat = value baseline */
#define GZ_SCALE 1000

static void gauge_place(int pg, int i)
{
    lv_obj_t *v = s_gz_val[pg][i], *u = s_gz_unit[pg][i];
    lv_obj_update_layout(v);
    lv_obj_update_layout(u);
    const lv_font_t *vf = lv_obj_get_style_text_font(v, 0), *uf = lv_obj_get_style_text_font(u, 0);
    lv_coord_t vw = lv_obj_get_width(v), uw = lv_label_get_text(u)[0] ? lv_obj_get_width(u) + 3 : 0;
    lv_coord_t x = s_gz_cx[pg][i] - (vw + uw) / 2, base = s_gz_flat[pg][i] - 2;   /* baseline on the flat side */
    lv_obj_set_pos(v, x, base - (vf->line_height - vf->base_line));
    lv_obj_set_pos(u, x + vw + 3, base - (uf->line_height - uf->base_line));
}

/* Arc, value and name sized to the block; the name takes one or two lines (then the arc
 * gets smaller), ending in "..." only after the second */
static void gauge_layout(int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk), h = lv_area_get_height(&blk);
    lv_obj_t *a = s_gz_arc[pg][i], *n = s_gz_name[pg][i];
    const lv_font_t *nf = lv_obj_get_style_text_font(n, 0);
    lv_point_t sz;
    lv_txt_get_size(&sz, lv_label_get_text(n), nf, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    /* two lines only between words: a single word too wide ends in "..." instead of
     * breaking inside it */
    const char *t = lv_label_get_text(n);
    bool wrap = sz.x > w - 4 && strchr(t, ' ');
    for (const char *p = t; wrap && *p; ) {   /* every word must fit a line */
        size_t l = strcspn(p, " ");
        char word[40];
        snprintf(word, sizeof(word), "%.*s", (int)LV_MIN(l, sizeof(word) - 1), p);
        lv_point_t ws;
        lv_txt_get_size(&ws, word, nf, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (ws.x > w - 4) wrap = false;
        p += l;
        while (*p == ' ') p++;
    }
    lv_coord_t nh = nf->line_height * (wrap ? 2 : 1);
    /* landscape: the value's digits centred on the block, the flat edge of the (small) arc
     * through the value's middle; portrait: arc, value and name centred as a whole, the
     * value's baseline on the flat edge */
    lv_coord_t cy = blk.y1 + h / 2, cx = blk.x1 + w / 2;
    const lv_font_t *vf = &lv_font_latin_28;
    lv_coord_t D = 0, base = 0, flat = 0;
    for (int pass = 0; pass < 3; pass++) {
        lv_font_glyph_dsc_t g;
        lv_coord_t dh = lv_font_get_glyph_dsc(vf, &g, '0', 0) ? g.box_h : vf->line_height / 2;
        if (LAYOUT_GRID ? w > 2 * h : s_landscape) {   /* wide, low block: centred on the value */
            base = cy + dh / 2;
            flat = cy;
            D = LV_MAX(LV_MIN(w - 24, 2 * (flat - blk.y1 - 4)), 40);
        } else {                          /* arc, value and name centred as a whole */
            D = LV_MAX(LV_MIN(w - 24, 2 * (h - nh - 6 - 2 * 12)), 40);   /* 12 px above and below */
            flat = blk.y1 + (h - (D / 2 + 6 + nh)) / 2 + D / 2;
            base = flat;
        }
        const lv_font_t *want = (LAYOUT_GRID && D >= 220) ? &lv_font_latin_36 :   /* a big gauge: bigger value */
                                D >= 120 ? &lv_font_latin_28 : D >= 96 ? &lv_font_latin_20 : &lv_font_latin_16;
        if (want == vf) break;
        vf = want;
    }
    lv_obj_set_size(a, D, D);
    lv_obj_set_pos(a, cx - D / 2, flat - D / 2);
    lv_obj_set_style_arc_width(a, LV_MAX(D / 8, 6), LV_PART_MAIN);
    lv_obj_set_style_arc_width(a, LV_MAX(D / 8, 6), LV_PART_INDICATOR);
    s_gz_cx[pg][i] = cx;
    s_gz_flat[pg][i] = base + 2;          /* gauge_place puts the baseline 2 px above this */
    if (!s_crisp[GI(pg, i)]) lv_obj_set_style_text_font(s_gz_val[pg][i], vf, 0);
    lv_obj_set_size(n, w - 4, nh);
    lv_obj_set_pos(n, blk.x1 + 2, base + 6);
    gauge_place(pg, i);
}

static void create_gauge(lv_obj_t *page, int pg, int i)
{
    lv_obj_t *a = lv_arc_create(page);
    lv_obj_remove_style(a, NULL, LV_PART_KNOB);
    lv_obj_clear_flag(a, LV_OBJ_FLAG_CLICKABLE);
    lv_arc_set_rotation(a, 180);
    lv_arc_set_bg_angles(a, 0, 180);
    lv_arc_set_range(a, 0, GZ_SCALE);
    lv_arc_set_value(a, 0);
    lv_obj_set_style_pad_all(a, 0, 0);
    lv_obj_set_style_arc_rounded(a, false, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(a, false, LV_PART_INDICATOR);
    lv_obj_set_style_arc_opa(a, LV_OPA_30, LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, COL_SEC(s_light), LV_PART_MAIN);
    lv_obj_set_style_arc_color(a, COL_ACCENT(s_light), LV_PART_INDICATOR);   /* HA's primary */
    s_gz_arc[pg][i] = a;

    lv_obj_t *v = lv_label_create(page), *u = lv_label_create(page), *n = lv_label_create(page);
    lv_obj_set_style_text_font(u, &lv_font_latin_14, 0);
    lv_obj_set_style_text_font(n, &lv_font_latin_16, 0);
    lv_obj_set_style_text_color(v, COL_MAIN(s_light), 0);
    lv_obj_set_style_text_color(u, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(n, COL_SEC(s_light), 0);
    lv_label_set_text(v, "--");
    lv_label_set_text(u, "");
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    lv_label_set_text(n, it->name[0] ? it->name : it->entity);
    lv_label_set_long_mode(n, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(n, LV_TEXT_ALIGN_CENTER, 0);
    s_gz_val[pg][i] = v; s_gz_unit[pg][i] = u; s_gz_name[pg][i] = n;
    gauge_layout(pg, i);
}

static void gauge_update(int pg, int i, const char *value, const char *unit, const char *name)
{
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    int g = GI(pg, i);
    bool crisp = s_crisp[g];
    crisp_off(g);
    lv_label_set_text(s_gz_val[pg][i], value);
    lv_label_set_text(s_gz_unit[pg][i], unit);
    if (!it->name[0] && name && strcmp(lv_label_get_text(s_gz_name[pg][i]), name)) {
        lv_label_set_text(s_gz_name[pg][i], name);
        gauge_layout(pg, i);              /* one or two name lines */
    }
    gauge_place(pg, i);
    page_relayout(pg);                    /* re-applies a tapped gauge's growth */
    if (crisp) crisp_on(g);
    char *end;
    float v = strtof(value, &end);
    if (end == value) { lv_arc_set_value(s_gz_arc[pg][i], 0); return; }
    float f = (v - it->min) / (it->max - it->min);
    lv_arc_set_value(s_gz_arc[pg][i], (int16_t)(LV_CLAMP(0.0f, f, 1.0f) * GZ_SCALE));
    uint32_t col = 0x03A9F4;              /* severity: the highest threshold reached, like HA */
    static const uint32_t SEV[3] = { 0x43A047, 0xFFA600, 0xDB4437 };
    for (int k = 0; k < 3; k++) if (!isnan(it->sev[k]) && v >= it->sev[k]) col = SEV[k];
    lv_obj_set_style_arc_color(s_gz_arc[pg][i], lv_color_hex(col), LV_PART_INDICATOR);
}

/* ---- Glance cards: one cell per entity, icon over name over state ---- */
static lv_obj_t *s_gl_name[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS], *s_gl_state[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];

/* A cell's icon size and fonts from its own block; big = the larger text goes with it */
static int glance_pick(int pg, int i, bool *big)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk), h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    bool name = !(it->flags & LAYOUT_GLANCE_NO_NAME), state = !(it->flags & LAYOUT_GLANCE_NO_STATE);
    lv_coord_t text = (name ? lv_font_latin_14.line_height + 2 : 0) + (state ? lv_font_latin_16.line_height : 0);
    int ih = grid_glance_icon(w, h, text);
    *big = false;
    if (ih >= 72) {                       /* big cell: bigger text too, if the icon still fits then */
        lv_coord_t bt = (name ? lv_font_latin_16.line_height + 2 : 0) + (state ? lv_font_latin_28.line_height : 0);
        int bi = grid_glance_icon(w, h, bt);
        if (bi >= 72) { ih = bi; *big = true; }
    }
    return ih;
}

static void create_glance(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk), h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    bool name = !(it->flags & LAYOUT_GLANCE_NO_NAME), state = !(it->flags & LAYOUT_GLANCE_NO_STATE);
    const lv_font_t *nf = &lv_font_latin_14, *sf = &lv_font_latin_16;
    lv_coord_t text, ih = 0;
    if (icon_slot(pg, i)) {
        /* every cell of the card gets the same icon and text size: the smallest any cell allows
         * (cells differ by a pixel or two, and the last row by its height) */
        bool big;
        ih = glance_pick(pg, i, &big);
#if LAYOUT_GRID
        const layout_page_t *p = &s_layout.pages[pg];
        for (int k = 0; k < p->ncards; k++) {
            const layout_card_t *c = &p->cards[k];
            if (i < c->first || i >= c->first + c->n) continue;
            for (int j = c->first; j < c->first + c->n; j++) {
                bool bj = false;
                int ij = icon_slot(pg, j) ? glance_pick(pg, j, &bj) : ih;
                if (ij < ih || (ij == ih && !bj)) { ih = ij; big = bj; }
            }
            break;
        }
#endif
        if (big) { nf = &lv_font_latin_16; sf = &lv_font_latin_28; }
    }
    text = (name ? nf->line_height + 2 : 0) + (state ? sf->line_height : 0);
    lv_coord_t gap = ih ? 4 : 0, y = blk.y1 + (h - (ih + gap + text)) / 2;
    if (ih) {
        lv_obj_t *o = icon_create(page, pg, i, icon_color(), ih);
        lv_obj_set_pos(o, blk.x1 + (w - ih) / 2, y);
        y += ih + gap;
    }
    lv_obj_t *labels[2] = { NULL, NULL };   /* [0] name, [1] state */
    for (int j = 0; j < 2; j++) {
        int k = 1 - j;                    /* state (value) first, name below it */
        if (k == 0 ? !name : !state) continue;
        lv_obj_t *l = lv_label_create(page);
        const lv_font_t *f = k == 0 ? nf : sf;
        lv_obj_set_style_text_font(l, f, 0);
        lv_obj_set_style_text_color(l, k == 0 ? COL_SEC(s_light) : COL_MAIN(s_light), 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, w - 12, f->line_height);   /* 12 px between neighbouring cells */
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(l, blk.x1 + 6, y);
        lv_label_set_text(l, k == 0 ? (it->name[0] ? it->name : it->entity) : "--");
        y += f->line_height + 2;
        labels[k] = l;
    }
    s_gl_name[pg][i] = labels[0];
    s_gl_state[pg][i] = labels[1];
}

static void glance_update(int pg, int i, const char *value, const char *unit, const char *name)
{
    if (s_gl_state[pg][i]) lv_label_set_text_fmt(s_gl_state[pg][i], "%s%s%s", value, unit[0] ? " " : "", unit);
    if (s_gl_name[pg][i] && !s_layout.pages[pg].items[i].name[0] && name) lv_label_set_text(s_gl_name[pg][i], name);
}

/* ---- Entities cards: one row per entity, icon and name on the left, state on the right.
 * Landscape blocks are columns: those rows are drawn like glance cells. Same labels as glance. */
static void create_entity_row(lv_obj_t *page, int pg, int i)
{
    if (TILE_LAND) { create_glance(page, pg, i); return; }   /* grid: always rows */
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk), h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    int isz = grid_row_icon(h);           /* roomy rows: bigger icon and text */
    const lv_font_t *f = isz == 72 ? &lv_font_latin_28 : isz == 48 ? &lv_font_latin_22 : &lv_font_latin_16;
    lv_coord_t x = blk.x1 + TEXT_PAD, cy = blk.y1 + h / 2;
    if (icon_slot(pg, i)) {
        lv_obj_t *o = icon_create(page, pg, i, icon_color(), isz);
        lv_obj_set_pos(o, x, cy - isz / 2);
        x += isz + 8;
    }
    lv_coord_t sw = (w - TEXT_PAD) * 2 / 5;     /* state column, right-aligned */
    lv_obj_t *st = lv_label_create(page);
    lv_obj_set_style_text_font(st, f, 0);
    lv_obj_set_style_text_color(st, COL_MAIN(s_light), 0);
    lv_label_set_long_mode(st, LV_LABEL_LONG_DOT);
    lv_obj_set_size(st, sw, f->line_height);
    lv_obj_set_style_text_align(st, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_pos(st, blk.x2 - TEXT_PAD - sw, cy - f->line_height / 2);
    lv_label_set_text(st, "--");
    lv_obj_t *nm = lv_label_create(page);
    lv_obj_set_style_text_font(nm, f, 0);
    lv_obj_set_style_text_color(nm, COL_SEC(s_light), 0);
    lv_label_set_long_mode(nm, LV_LABEL_LONG_DOT);
    lv_obj_set_size(nm, LV_MAX(blk.x2 - TEXT_PAD - sw - 6 - x, 10), f->line_height);
    lv_obj_set_pos(nm, x, cy - f->line_height / 2);
    lv_label_set_text(nm, it->name[0] ? it->name : it->entity);
    s_gl_name[pg][i] = nm;
    s_gl_state[pg][i] = st;
}

/* ---- Thermostat cards: target temperature between - and +, mode/action and current below.
 * Taps change the target here at once; it is sent 1 s after the last tap, and HA's (older)
 * target is ignored until a few seconds after that. ---- */
#define TH_BTN 44                         /* round - / + buttons */
#define TH_SEND_MS 1000
#define TH_HOLD_MS 4000
typedef struct {
    lv_obj_t *name, *tgt, *info, *btn[2];
    float val, min, max, step;
    bool has_val, pending;
    uint32_t sent_at;                     /* lv_tick of the last set_temperature, 0 = none */
    lv_timer_t *timer;
} th_t;
static BSP_BIG_BSS th_t s_th[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];

static void th_show(int pg, int i)
{
    th_t *t = &s_th[pg][i];
    if (!t->tgt) return;
    char b[16] = "--°";
    if (t->has_val) snprintf(b, sizeof(b), "%.*f°", t->step < 1 ? 1 : 0, t->val);   /* LVGL's printf: no floats */
    lv_label_set_text(t->tgt, b);
}

static void th_paint(int pg, int i)
{
    th_t *t = &s_th[pg][i];
    if (!t->tgt) return;
    lv_obj_set_style_text_color(t->name, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(t->info, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(t->tgt, COL_MAIN(s_light), 0);
    for (int k = 0; k < 2; k++) {
        lv_obj_set_style_bg_color(t->btn[k], COL_CARD(s_light), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(t->btn[k], 0), COL_MAIN(s_light), 0);
    }
}

static void create_thermostat(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk), h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    th_t *t = &s_th[pg][i];
    const lv_font_t *tf = w >= 3 * TH_BTN + 100 && h >= 110 ? &lv_font_clock_36 : &lv_font_clock_28;   /* digits; ° from latin_22 */
    const lv_font_t *sf = &lv_font_latin_14;
    lv_coord_t total = sf->line_height + 4 + LV_MAX(tf->line_height, TH_BTN) + 4 + sf->line_height;
    lv_coord_t y = blk.y1 + LV_MAX((h - total) / 2, 0), cx = blk.x1 + w / 2;
    t->name = lv_label_create(page);
    lv_obj_set_style_text_font(t->name, sf, 0);
    lv_label_set_long_mode(t->name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(t->name, w - 16, sf->line_height);
    lv_obj_set_style_text_align(t->name, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(t->name, blk.x1 + 8, y);
    lv_label_set_text(t->name, it->name[0] ? it->name : it->entity);
    y += sf->line_height + 4;
    lv_coord_t mid = y + LV_MAX(tf->line_height, TH_BTN) / 2;
    t->tgt = lv_label_create(page);
    lv_obj_set_style_text_font(t->tgt, tf, 0);
    lv_obj_set_style_text_align(t->tgt, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(t->tgt, w - 2 * TH_BTN - 24);
    lv_obj_set_pos(t->tgt, cx - (w - 2 * TH_BTN - 24) / 2, mid - tf->line_height / 2);
    for (int k = 0; k < 2; k++) {
        lv_obj_t *b = lv_obj_create(page);
        lv_obj_remove_style_all(b);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);   /* taps: thermostat_tap */
        lv_obj_set_size(b, TH_BTN, TH_BTN);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(b, BTN_OPA, 0);
        lv_obj_set_pos(b, k ? blk.x2 - 8 - TH_BTN : blk.x1 + 8, mid - TH_BTN / 2);
        lv_obj_t *l = lv_label_create(b);
        lv_obj_set_style_text_font(l, &lv_font_latin_20, 0);
        lv_label_set_text(l, k ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS);
        lv_obj_center(l);
        t->btn[k] = b;
    }
    y += LV_MAX(tf->line_height, TH_BTN) + 4;
    t->info = lv_label_create(page);
    lv_obj_set_style_text_font(t->info, sf, 0);
    lv_label_set_long_mode(t->info, LV_LABEL_LONG_DOT);
    lv_obj_set_size(t->info, w - 16, sf->line_height);
    lv_obj_set_style_text_align(t->info, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(t->info, blk.x1 + 8, y);
    lv_label_set_text(t->info, "");
    th_show(pg, i);
    th_paint(pg, i);
}

static void th_send_cb(lv_timer_t *tm)
{
    int idx = (int)(intptr_t)tm->user_data, pg = idx / LAYOUT_MAX_ROWS, i = idx % LAYOUT_MAX_ROWS;
    th_t *t = &s_th[pg][i];
    t->timer = NULL;
    lv_timer_del(tm);
    if (!t->pending || pg >= PAGE_COUNT || i >= ROWS(pg) || KIND(pg, i) != LAYOUT_THERMOSTAT) return;
    t->pending = false;
    t->sent_at = lv_tick_get() | 1;
    ha_client_set_target(pg, i, t->val);
}

/* A tap on a thermostat's - or + (with some slack around them) */
static bool thermostat_tap(lv_point_t p)
{
    int pg = s_page;
    if (pg >= PAGE_COUNT) return false;
    for (int i = 0; i < ROWS(pg); i++) {
        th_t *t = &s_th[pg][i];
        if (KIND(pg, i) != LAYOUT_THERMOSTAT || !t->tgt) continue;
        for (int k = 0; k < 2; k++) {
            lv_area_t a;
            lv_obj_get_coords(t->btn[k], &a);
            if (p.x < a.x1 - 10 || p.x > a.x2 + 10 || p.y < a.y1 - 10 || p.y > a.y2 + 10) continue;
            if (!t->has_val) return true;
            float v = t->val + (k ? t->step : -t->step);
            if (v < t->min) v = t->min;
            if (v > t->max) v = t->max;
            t->val = roundf(v / t->step) * t->step;
            t->pending = true;
            th_show(pg, i);
            if (t->timer) lv_timer_reset(t->timer);
            else t->timer = lv_timer_create(th_send_cb, TH_SEND_MS, (void *)(intptr_t)(pg * LAYOUT_MAX_ROWS + i));
            return true;
        }
    }
    return false;
}

static void ha_climate_changed(int page, int row, const ha_climate_t *c, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page < 0 || page >= PAGE_COUNT || row < 0 || row >= ROWS(page) || KIND(page, row) != LAYOUT_THERMOSTAT || !s_th[page][row].tgt) {
        lvgl_port_unlock();
        return;
    }
    th_t *t = &s_th[page][row];
    char *e;
    float v;
    t->min = (v = strtof(c->min, &e), e != c->min) ? v : 7;
    t->max = (v = strtof(c->max, &e), e != c->max && v > t->min) ? v : 35;
    t->step = (v = strtof(c->step, &e), e != c->step && v > 0) ? v : 0.5f;
    bool hold = t->pending || (t->sent_at && lv_tick_elaps(t->sent_at) < TH_HOLD_MS);
    if (!hold) {
        v = strtof(c->target, &e);
        t->has_val = e != c->target;
        if (t->has_val) t->val = v;
        th_show(page, row);
    }
    if (name && !s_layout.pages[page].items[row].name[0]) lv_label_set_text(t->name, name);
    static const struct { const char *k, *v; } TXT[] = {
        {"heating", "Heating"}, {"cooling", "Cooling"}, {"idle", "Idle"}, {"drying", "Drying"},
        {"fan", "Fan"}, {"preheating", "Preheating"}, {"off", "Off"},
        {"heat", "Heat"}, {"cool", "Cool"}, {"heat_cool", "Heat/Cool"}, {"auto", "Auto"}, {"dry", "Dry"},
        {"fan_only", "Fan"}, {"unavailable", "Unavailable"},
    };
    const char *st = !strcmp(c->mode, "off") || !c->action[0] ? c->mode : c->action, *txt = st;
    for (size_t k = 0; k < sizeof(TXT) / sizeof(TXT[0]); k++) if (!strcmp(st, TXT[k].k)) txt = TXT[k].v;
    if (c->cur[0]) lv_label_set_text_fmt(t->info, "%s%s%s°", txt, txt[0] ? " · " : "", c->cur);
    else lv_label_set_text(t->info, txt);
    lvgl_port_unlock();
}

/* ---- Media control cards: name, title and artist, play/pause and next buttons. A tap
 * flips the play/pause symbol at once; HA's next state confirms it. ---- */
typedef struct {
    lv_obj_t *name, *title, *artist, *btn[2];
    char state[16];
} med_t;
static BSP_BIG_BSS med_t s_med[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];

static void med_paint(int pg, int i)
{
    med_t *m = &s_med[pg][i];
    if (!m->title) return;
    lv_obj_set_style_text_color(m->name, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(m->artist, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(m->title, COL_MAIN(s_light), 0);
    for (int k = 0; k < 2; k++) {
        lv_obj_set_style_bg_color(m->btn[k], COL_CARD(s_light), 0);
        lv_obj_set_style_text_color(lv_obj_get_child(m->btn[k], 0), COL_MAIN(s_light), 0);
    }
    lv_label_set_text(lv_obj_get_child(m->btn[0], 0), !strcmp(m->state, "playing") ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
}

static void create_media(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int w = lv_area_get_width(&blk), h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    med_t *m = &s_med[pg][i];
    const lv_font_t *sf = &lv_font_latin_14, *tf = &lv_font_latin_16;
    lv_coord_t text = sf->line_height + 2 + tf->line_height + 2 + sf->line_height;
    bool side = w >= 220;                 /* buttons right of the text, else below it */
    lv_coord_t bw = 2 * TH_BTN + 8, tw = side ? w - 2 * TEXT_PAD - bw - 8 : w - 2 * TEXT_PAD;
    lv_coord_t total = side ? LV_MAX(text, TH_BTN) : text + 6 + TH_BTN;
    lv_coord_t y = blk.y1 + LV_MAX((h - total) / 2, 0), ty = side ? y + (total - text) / 2 : y;
    lv_obj_t **ls[3] = { &m->name, &m->title, &m->artist };
    for (int k = 0; k < 3; k++) {
        const lv_font_t *f = k == 1 ? tf : sf;
        lv_obj_t *l = lv_label_create(page);
        lv_obj_set_style_text_font(l, f, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_size(l, tw, f->line_height);
        lv_obj_set_style_text_align(l, side ? LV_TEXT_ALIGN_LEFT : LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_pos(l, blk.x1 + TEXT_PAD, ty);
        lv_label_set_text(l, k == 0 ? (it->name[0] ? it->name : it->entity) : k == 1 ? "--" : "");
        ty += f->line_height + 2;
        *ls[k] = l;
    }
    lv_coord_t bx = side ? blk.x2 - 8 - bw + 1 : blk.x1 + (w - bw) / 2, by = side ? y + (total - TH_BTN) / 2 : y + text + 6;
    for (int k = 0; k < 2; k++) {
        lv_obj_t *b = lv_obj_create(page);
        lv_obj_remove_style_all(b);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);   /* taps: media_tap */
        lv_obj_set_size(b, TH_BTN, TH_BTN);
        lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(b, BTN_OPA, 0);
        lv_obj_set_pos(b, bx + k * (TH_BTN + 8), by);
        lv_obj_t *l = lv_label_create(b);
        lv_obj_set_style_text_font(l, &lv_font_latin_20, 0);
        lv_label_set_text(l, k ? LV_SYMBOL_NEXT : LV_SYMBOL_PLAY);
        lv_obj_center(l);
        m->btn[k] = b;
    }
    med_paint(pg, i);
}

static bool media_tap(lv_point_t p)
{
    int pg = s_page;
    if (pg >= PAGE_COUNT) return false;
    for (int i = 0; i < ROWS(pg); i++) {
        med_t *m = &s_med[pg][i];
        if (KIND(pg, i) != LAYOUT_MEDIA || !m->title) continue;
        for (int k = 0; k < 2; k++) {
            lv_area_t a;
            lv_obj_get_coords(m->btn[k], &a);
            if (p.x < a.x1 - 6 || p.x > a.x2 + 6 || p.y < a.y1 - 10 || p.y > a.y2 + 10) continue;
            if (!strcmp(m->state, "unavailable") || !m->state[0]) return true;
            if (!k) {                     /* optimistic */
                snprintf(m->state, sizeof(m->state), "%s", strcmp(m->state, "playing") ? "playing" : "paused");
                med_paint(pg, i);
            }
            ha_client_media(pg, i, k ? HA_MEDIA_NEXT : HA_MEDIA_PLAY_PAUSE);
            return true;
        }
    }
    return false;
}

static void ha_media_changed(int page, int row, const char *state, const char *title, const char *artist, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_MEDIA && s_med[page][row].title) {
        med_t *m = &s_med[page][row];
        snprintf(m->state, sizeof(m->state), "%s", state);
        static const struct { const char *k, *v; } TXT[] = {
            {"off", "Off"}, {"idle", "Idle"}, {"standby", "Standby"}, {"on", "On"}, {"paused", "Paused"},
            {"playing", "Playing"}, {"buffering", "Buffering"}, {"unavailable", "Unavailable"}, {"", "--"},
        };
        const char *txt = state;
        for (size_t k = 0; k < sizeof(TXT) / sizeof(TXT[0]); k++) if (!strcmp(state, TXT[k].k)) txt = TXT[k].v;
        lv_label_set_text(m->title, title[0] ? title : txt);   /* nothing playing: the state */
        lv_label_set_text(m->artist, artist);
        if (name && !s_layout.pages[page].items[row].name[0]) lv_label_set_text(m->name, name);
        med_paint(page, row);
    }
    lvgl_port_unlock();
}

/* ---- Light cards: name and brightness, an on/off button and a brightness bar. A tap on
 * the bar sets the brightness there (a drag would fight the page swipe); it is sent 0.6 s
 * after the last tap, and HA's older state is ignored until a few seconds after that. ---- */
#define LT_BAR_H 14
typedef struct {
    lv_obj_t *name, *pct, *btn, *bar;
    char state[16];
    int val;                              /* brightness %, -1 = none */
    bool pending;
    uint32_t sent_at;
    lv_timer_t *timer;
} lt_t;
static BSP_BIG_BSS lt_t s_lt[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];

static void lt_paint(int pg, int i)
{
    lt_t *t = &s_lt[pg][i];
    if (!t->bar) return;
    bool on = !strcmp(t->state, "on");
    lv_obj_set_style_text_color(t->name, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(t->pct, COL_MAIN(s_light), 0);
    lv_obj_set_style_bg_color(t->btn, on ? lv_color_hex(BTN_ON_COLOR) : COL_CARD(s_light), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(t->btn, 0), on ? lv_color_hex(0x1C1C1E) : COL_MAIN(s_light), 0);
    lv_obj_set_style_bg_color(t->bar, COL_CARD(s_light), LV_PART_MAIN);
    lv_obj_set_style_bg_color(t->bar, on ? lv_color_hex(BTN_ON_COLOR) : COL_SEC(s_light), LV_PART_INDICATOR);
    lv_bar_set_value(t->bar, on && t->val > 0 ? t->val : 0, LV_ANIM_OFF);
    const char *txt = !strcmp(t->state, "off") ? "Off" : !strcmp(t->state, "unavailable") || !t->state[0] ? "--" : NULL;
    if (txt) lv_label_set_text(t->pct, txt);
    else if (t->val >= 0) lv_label_set_text_fmt(t->pct, "%d %%", t->val);
    else lv_label_set_text(t->pct, "On");
}

static void create_light(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    lt_t *t = &s_lt[pg][i];
    const lv_font_t *sf = &lv_font_latin_14, *vf = &lv_font_latin_16;
    lv_coord_t total = vf->line_height + 6 + TH_BTN;
    lv_coord_t y = blk.y1 + LV_MAX((h - total) / 2, 0), x = blk.x1 + TEXT_PAD, r = blk.x2 - TEXT_PAD;
    t->pct = lv_label_create(page);
    lv_obj_set_style_text_font(t->pct, vf, 0);
    lv_obj_set_style_text_align(t->pct, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_size(t->pct, 60, vf->line_height);
    lv_obj_set_pos(t->pct, r - 60, y);
    t->name = lv_label_create(page);
    lv_obj_set_style_text_font(t->name, sf, 0);
    lv_label_set_long_mode(t->name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(t->name, LV_MAX(r - 66 - x, 10), sf->line_height);
    lv_obj_set_pos(t->name, x, y + vf->line_height - sf->line_height);
    lv_label_set_text(t->name, it->name[0] ? it->name : it->entity);
    y += vf->line_height + 6;
    t->btn = lv_obj_create(page);
    lv_obj_remove_style_all(t->btn);
    lv_obj_clear_flag(t->btn, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);   /* taps: light_tap */
    lv_obj_set_size(t->btn, TH_BTN, TH_BTN);
    lv_obj_set_style_radius(t->btn, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(t->btn, BTN_OPA, 0);
    lv_obj_set_pos(t->btn, x, y);
    lv_obj_t *l = lv_label_create(t->btn);
    lv_obj_set_style_text_font(l, &lv_font_latin_20, 0);
    lv_label_set_text(l, LV_SYMBOL_POWER);
    lv_obj_center(l);
    t->bar = lv_bar_create(page);
    lv_obj_clear_flag(t->bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_size(t->bar, LV_MAX(r - (x + TH_BTN + 12), 20), LT_BAR_H);
    lv_obj_set_pos(t->bar, x + TH_BTN + 12, y + (TH_BTN - LT_BAR_H) / 2);
    lv_bar_set_range(t->bar, 0, 100);
    lv_obj_set_style_radius(t->bar, LT_BAR_H / 2, LV_PART_MAIN);
    lv_obj_set_style_radius(t->bar, LT_BAR_H / 2, LV_PART_INDICATOR);
    t->val = -1;
    lt_paint(pg, i);
}

static void lt_send_cb(lv_timer_t *tm)
{
    int idx = (int)(intptr_t)tm->user_data, pg = idx / LAYOUT_MAX_ROWS, i = idx % LAYOUT_MAX_ROWS;
    lt_t *t = &s_lt[pg][i];
    t->timer = NULL;
    lv_timer_del(tm);
    if (!t->pending || pg >= PAGE_COUNT || i >= ROWS(pg) || KIND(pg, i) != LAYOUT_LIGHT) return;
    t->pending = false;
    t->sent_at = lv_tick_get() | 1;
    ha_client_light(pg, i, t->val);
}

static bool light_tap(lv_point_t p)
{
    int pg = s_page;
    if (pg >= PAGE_COUNT) return false;
    for (int i = 0; i < ROWS(pg); i++) {
        lt_t *t = &s_lt[pg][i];
        if (KIND(pg, i) != LAYOUT_LIGHT || !t->bar) continue;
        if (!strcmp(t->state, "unavailable") || !t->state[0]) continue;
        lv_area_t a;
        lv_obj_get_coords(t->btn, &a);
        if (p.x >= a.x1 - 8 && p.x <= a.x2 + 8 && p.y >= a.y1 - 8 && p.y <= a.y2 + 8) {
            snprintf(t->state, sizeof(t->state), "%s", strcmp(t->state, "on") ? "on" : "off");   /* optimistic */
            t->sent_at = lv_tick_get() | 1;
            lt_paint(pg, i);
            ha_client_light(pg, i, -1);
            return true;
        }
        lv_obj_get_coords(t->bar, &a);
        if (p.x >= a.x1 - 4 && p.x <= a.x2 + 4 && p.y >= a.y1 - 16 && p.y <= a.y2 + 16) {
            int v = (p.x - a.x1) * 100 / LV_MAX(a.x2 - a.x1, 1);
            t->val = v < 1 ? 1 : v > 100 ? 100 : v;
            snprintf(t->state, sizeof(t->state), "on");
            t->pending = true;
            lt_paint(pg, i);
            if (t->timer) lv_timer_reset(t->timer);
            else t->timer = lv_timer_create(lt_send_cb, 600, (void *)(intptr_t)(pg * LAYOUT_MAX_ROWS + i));
            return true;
        }
    }
    return false;
}

static void ha_light_changed(int page, int row, const char *state, int pct, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_LIGHT && s_lt[page][row].bar) {
        lt_t *t = &s_lt[page][row];
        if (!t->pending && !(t->sent_at && lv_tick_elaps(t->sent_at) < TH_HOLD_MS)) {
            snprintf(t->state, sizeof(t->state), "%s", state);
            t->val = pct;
        }
        if (name && !s_layout.pages[page].items[row].name[0]) lv_label_set_text(t->name, name);
        lt_paint(page, row);
    }
    lvgl_port_unlock();
}

/* ---- Alarm-panel cards (issue #53): name and state, then the arm buttons (the card's
 * `states`) while disarmed, else a Disarm button, like HA's card. A code is typed on the
 * shared keypad (alarm_pad_open) and sent once; it is never kept. ---- */
#define AL_MAX 6
#define AL_RED 0xDB4437
typedef struct {
    lv_obj_t *name, *state, *btn[AL_MAX];
    lv_coord_t x, w, y;                   /* where the button row goes */
    uint8_t cmd[AL_MAX];                  /* ha_alarm_cmd_t of each visible button */
    uint8_t n;                            /* visible buttons */
    uint8_t code;                         /* code_format: 0 none, 1 number, 2 text */
    bool arm_code;                        /* a code is needed to arm too */
    char st[24];
} al_t;
static al_t *s_al[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];   /* allocated per card, freed with it */

static void al_free_cb(lv_event_t *e)   /* the card's own struct: a rebuilt card may already hold its slot */
{
    al_t *a = lv_event_get_user_data(e);
    for (int pg = 0; pg < LAYOUT_MAX_PAGES; pg++)
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++)
            if (s_al[pg][i] == a) s_al[pg][i] = NULL;
    free(a);
}

static void al_paint(int pg, int i)
{
    al_t *a = s_al[pg][i];
    if (!a) return;
    static const struct { const char *k, *v; } TXT[] = {
        {"disarmed", "Disarmed"}, {"armed_home", "Armed home"}, {"armed_away", "Armed away"}, {"armed_night", "Armed night"},
        {"armed_vacation", "Armed vacation"}, {"armed_custom_bypass", "Armed custom"}, {"pending", "Pending"},
        {"arming", "Arming"}, {"disarming", "Disarming"}, {"triggered", "Triggered"}, {"unavailable", "Unavailable"}, {"", "--"},
    };
    const char *txt = a->st;
    for (size_t k = 0; k < sizeof(TXT) / sizeof(TXT[0]); k++) if (!strcmp(a->st, TXT[k].k)) txt = TXT[k].v;
    lv_label_set_text(a->state, txt);
    lv_obj_set_style_text_color(a->name, COL_SEC(s_light), 0);
    lv_obj_set_style_text_color(a->state, !strcmp(a->st, "triggered") ? lv_color_hex(AL_RED) : COL_MAIN(s_light), 0);
    static const struct { uint8_t bit, cmd; const char *label; } ARM[] = {
        { LAYOUT_ALARM_HOME, HA_ALARM_HOME, "Home" }, { LAYOUT_ALARM_AWAY, HA_ALARM_AWAY, "Away" },
        { LAYOUT_ALARM_NIGHT, HA_ALARM_NIGHT, "Night" }, { LAYOUT_ALARM_VACATION, HA_ALARM_VACATION, "Vacation" },
        { LAYOUT_ALARM_BYPASS, HA_ALARM_BYPASS, "Custom" },
    };
    const char *label[AL_MAX];
    a->n = 0;
    if (!strcmp(a->st, "disarmed")) {
        for (size_t k = 0; k < sizeof(ARM) / sizeof(ARM[0]); k++)
            if (s_layout.pages[pg].items[i].flags & ARM[k].bit) { a->cmd[a->n] = ARM[k].cmd; label[a->n++] = ARM[k].label; }
    } else if (a->st[0] && strcmp(a->st, "unavailable")) {
        a->cmd[0] = HA_ALARM_DISARM; label[0] = "Disarm"; a->n = 1;
    }
    lv_coord_t gap = 6, bw = a->n ? (a->w - (a->n - 1) * gap) / a->n : 0;
    for (int k = 0; k < AL_MAX; k++) {
        if (k >= a->n) { lv_obj_add_flag(a->btn[k], LV_OBJ_FLAG_HIDDEN); continue; }
        bool dis = a->cmd[k] == HA_ALARM_DISARM;
        lv_obj_clear_flag(a->btn[k], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(a->btn[k], bw, TH_BTN - 6);
        lv_obj_set_pos(a->btn[k], a->x + k * (bw + gap), a->y);
        lv_obj_set_style_bg_color(a->btn[k], dis ? lv_color_hex(AL_RED) : COL_CARD(s_light), 0);
        lv_obj_t *l = lv_obj_get_child(a->btn[k], 0);
        lv_obj_set_width(l, bw - 4);
        lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(l, dis ? lv_color_white() : COL_MAIN(s_light), 0);
        lv_label_set_text(l, label[k]);
        lv_obj_center(l);
    }
}

static void create_alarm(lv_obj_t *page, int pg, int i)
{
    lv_area_t blk;
    graph_block(GI(pg, i), &blk);
    int h = lv_area_get_height(&blk);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    al_t *a = calloc(1, sizeof(*a));
    if (!a) return;
    s_al[pg][i] = a;
    const lv_font_t *sf = &lv_font_latin_14, *vf = &lv_font_latin_16;
    lv_coord_t total = vf->line_height + 8 + TH_BTN - 6;
    lv_coord_t y = blk.y1 + LV_MAX((h - total) / 2, 0), x = blk.x1 + TEXT_PAD, r = blk.x2 - TEXT_PAD;
    lv_coord_t tw = r - x;
    a->state = lv_label_create(page);
    lv_obj_add_event_cb(a->state, al_free_cb, LV_EVENT_DELETE, a);
    lv_obj_set_style_text_font(a->state, vf, 0);
    lv_label_set_long_mode(a->state, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(a->state, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_size(a->state, tw * 9 / 20, vf->line_height);
    lv_obj_set_pos(a->state, r - tw * 9 / 20, y);
    a->name = lv_label_create(page);
    lv_obj_set_style_text_font(a->name, sf, 0);
    lv_label_set_long_mode(a->name, LV_LABEL_LONG_DOT);
    lv_obj_set_size(a->name, tw * 11 / 20 - 6, sf->line_height);
    lv_obj_set_pos(a->name, x, y + vf->line_height - sf->line_height);
    lv_label_set_text(a->name, it->name[0] ? it->name : it->entity);
    a->x = x; a->w = tw; a->y = y + vf->line_height + 8;
    for (int k = 0; k < AL_MAX; k++) {
        lv_obj_t *b = lv_obj_create(page);
        lv_obj_remove_style_all(b);
        lv_obj_clear_flag(b, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);   /* taps: alarm_tap */
        lv_obj_set_style_radius(b, 12, 0);
        lv_obj_set_style_bg_opa(b, BTN_OPA, 0);
        lv_obj_t *l = lv_label_create(b);
        lv_obj_set_style_text_font(l, sf, 0);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        a->btn[k] = b;
    }
    al_paint(pg, i);
}

static bool alarm_tap(lv_point_t p)
{
    int pg = s_page;
    if (pg >= PAGE_COUNT) return false;
    for (int i = 0; i < ROWS(pg); i++) {
        al_t *a = s_al[pg][i];
        if (KIND(pg, i) != LAYOUT_ALARM || !a) continue;
        for (int k = 0; k < a->n; k++) {
            lv_area_t r;
            lv_obj_get_coords(a->btn[k], &r);
            if (p.x < r.x1 - 3 || p.x > r.x2 + 3 || p.y < r.y1 - 10 || p.y > r.y2 + 10) continue;
            bool need = a->code && (a->cmd[k] == HA_ALARM_DISARM || a->arm_code);
            if (need && a->code == 1) alarm_pad_open(pg, i, a->cmd[k]);
            else {
                if (need) ESP_LOGW("ui", "alarm: text codes can't be entered on the board");
                ha_client_alarm(pg, i, (ha_alarm_cmd_t)a->cmd[k], NULL);   /* state follows from HA */
            }
            return true;
        }
    }
    return false;
}

static void ha_alarm_changed(int page, int row, const char *state, int code, bool arm_code, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_ALARM && s_al[page][row]) {
        al_t *a = s_al[page][row];
        snprintf(a->st, sizeof(a->st), "%s", state);
        a->code = code;
        a->arm_code = arm_code;
        if (name && !s_layout.pages[page].items[row].name[0]) lv_label_set_text(a->name, name);
        al_paint(page, row);
    }
    lvgl_port_unlock();
}

/* ---- Clock pages: the board's time (set from HA's responses), updated every second ---- */
/* one set per block, indexed GI(page, row) */
static lv_obj_t *s_clk_time[GRAPHS], *s_clk_small[GRAPHS];   /* no date, like HA's card */
static lv_obj_t *s_clk_bg[GRAPHS];   /* card background (unless no_background) */
static lv_timer_t *s_clk_timer;

static void clock_update(int gi)
{
    if (!s_clk_time[gi]) return;
    const layout_item_t *it = &s_layout.pages[GPG(gi)].items[GROW(gi)];
    uint8_t fl = it->flags;
    time_t now = time(NULL);
    struct tm t;
    /* the card's time_zone, else the board's (HA_TIMEZONE) */
    const char *zone = it->entity[0] ? tz_posix(it->entity) : NULL;
    if (zone) { setenv("TZ", zone, 1); tzset(); }
    localtime_r(&now, &t);
    if (zone) { setenv("TZ", HA_TIMEZONE, 1); tzset(); }
    char hm[8], small[8] = "";
    if (t.tm_year < 120) {                 /* before 2020: no time from HA yet */
        strcpy(hm, "--:--");
    } else {
        int h = t.tm_hour;
        if (fl & LAYOUT_CLOCK_12H) h = h % 12 ? h % 12 : 12;
        snprintf(hm, sizeof(hm), "%02d:%02d", h, t.tm_min);   /* zero padded: 07:05 */
        /* seconds and AM/PM go small beside the time: ":05 PM" */
        int n = 0;
        if (fl & LAYOUT_CLOCK_SECONDS) n = snprintf(small, sizeof(small), ":%02d", t.tm_sec);
        if (fl & LAYOUT_CLOCK_12H) snprintf(small + n, sizeof(small) - n, "%s%s", n ? " " : "", t.tm_hour < 12 ? "AM" : "PM");
    }
    lv_label_set_text(s_clk_time[gi], hm);
    lv_label_set_text(s_clk_small[gi], small);
    /* centre time + seconds/AM-PM together in the block */
    lv_area_t blk;
    graph_block(gi, &blk);
    lv_obj_update_layout(s_clk_time[gi]);
    lv_obj_update_layout(s_clk_small[gi]);
    lv_coord_t tw = lv_obj_get_width(s_clk_time[gi]), sw = small[0] ? lv_obj_get_width(s_clk_small[gi]) + 4 : 0;
    lv_coord_t th = lv_obj_get_height(s_clk_time[gi]);
    lv_obj_set_pos(s_clk_time[gi], blk.x1 + (lv_area_get_width(&blk) - tw - sw) / 2,
                   blk.y1 + (lv_area_get_height(&blk) - th) / 2);
    lv_obj_align_to(s_clk_small[gi], s_clk_time[gi], LV_ALIGN_OUT_RIGHT_BOTTOM, 4,
                    -(lv_obj_get_style_text_font(s_clk_time[gi], 0)->base_line -
                      lv_obj_get_style_text_font(s_clk_small[gi], 0)->base_line));
}

static void clock_tick(lv_timer_t *t)
{
    (void)t;
    for (int pg = 0; pg < PAGE_COUNT; pg++)
        for (int i = 0; i < ROWS(pg); i++)
            if (KIND(pg, i) == LAYOUT_CLOCK) clock_update(GI(pg, i));
}

/* clock_size small/medium/large = 22/48/72 px digits, smaller (72, 48, 36, 22) while the
 * time doesn't fit its block */
/* clock fonts, ascending: the text fonts below 24 px, then digits-only fonts (tools/make_fonts.py) */
static const lv_font_t *const CLOCK_FONTS[] = {
    &lv_font_latin_12, &lv_font_latin_14, &lv_font_latin_16, &lv_font_latin_22,   /* small steps */
    &lv_font_clock_24, &lv_font_clock_28, &lv_font_clock_32, &lv_font_clock_36, &lv_font_clock_40,
    &lv_font_clock_44, &lv_font_clock_48, &lv_font_clock_56, &lv_font_clock_64, &lv_font_clock_72,
};
static const uint8_t CLOCK_PX[] = { 12, 14, 16, 22, 24, 28, 32, 36, 40, 44, 48, 56, 64, 72 };
#define CLOCK_N (int)(sizeof(CLOCK_PX) / sizeof(CLOCK_PX[0]))

/* seconds / AM-PM beside the time, scaled with it */
static const lv_font_t *clock_small_font(const lv_font_t *time_font)
{
    int lh = time_font->line_height;
    return lh >= lv_font_clock_48.line_height ? &lv_font_latin_22
         : lh >= lv_font_clock_32.line_height ? &lv_font_latin_16 : &lv_font_latin_12;
}

static bool clock_fits(int i, uint8_t flags, lv_coord_t max_w, lv_coord_t max_h)
{
    const char *small = (flags & LAYOUT_CLOCK_SECONDS) && (flags & LAYOUT_CLOCK_12H) ? ":00 PM"
                      : flags & LAYOUT_CLOCK_SECONDS ? ":00" : flags & LAYOUT_CLOCK_12H ? "PM" : "";
    lv_point_t sz, extra = { 0, 0 };
    lv_txt_get_size(&sz, "00:00", CLOCK_FONTS[i], 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    if (small[0]) lv_txt_get_size(&extra, small, clock_small_font(CLOCK_FONTS[i]), 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return sz.x + (extra.x ? extra.x + 4 : 0) <= max_w && CLOCK_FONTS[i]->line_height <= max_h;
}

/* clock_size small/medium/large = 40/56/72 px. When a large clock wouldn't fit its block,
 * all three shrink by the same factor, so large stays bigger than medium and small. */
static const lv_font_t *clock_font(uint8_t flags, lv_coord_t max_w, lv_coord_t max_h)
{
    int target = (flags & LAYOUT_CLOCK_SIZE) == LAYOUT_CLOCK_LARGE ? 72 : (flags & LAYOUT_CLOCK_SIZE) == LAYOUT_CLOCK_MEDIUM ? 56 : 40;
    int fit = 0;   /* largest size that fits, measured with this clock's seconds/AM-PM */
    for (int i = CLOCK_N - 1; i >= 0; i--) if (clock_fits(i, flags, max_w, max_h)) { fit = i; break; }
    int want = target * CLOCK_PX[fit] / 72;
    int pick = 0;
    for (int i = 0; i < CLOCK_N; i++) if (CLOCK_PX[i] <= want) pick = i;
    return CLOCK_FONTS[pick];
}

static void create_clock(lv_obj_t *page, int pg, int i)
{
    int gi = GI(pg, i);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    lv_area_t blk;
    graph_block(gi, &blk);
    if (!(it->flags & LAYOUT_CLOCK_NO_BG)) {   /* translucent card panel */
        lv_obj_t *bg = lv_obj_create(page);
        lv_obj_remove_style_all(bg);
        lv_obj_clear_flag(bg, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_radius(bg, 14, 0);
        lv_obj_set_style_bg_opa(bg, BTN_OPA, 0);     /* 60 % transparent, like the buttons */
        lv_area_t cb;
        card_block(gi, &cb);
        lv_obj_set_size(bg, lv_area_get_width(&cb) - 2 * CARD_INSET, lv_area_get_height(&cb) - 2 * CARD_INSET);
        lv_obj_set_pos(bg, cb.x1 + CARD_INSET, cb.y1 + CARD_INSET);
        s_clk_bg[gi] = bg;
    }
    if (it->entity[0] && !tz_posix(it->entity))
        ESP_LOGW("clock", "time zone '%s' not known, using the board's", it->entity);
    s_clk_time[gi] = lv_label_create(page);
    const lv_font_t *tf = clock_font(it->flags, lv_area_get_width(&blk) - 24, lv_area_get_height(&blk) - 8);
    lv_obj_set_style_text_font(s_clk_time[gi], tf, 0);
    s_clk_small[gi] = lv_label_create(page);
    lv_obj_set_style_text_font(s_clk_small[gi], clock_small_font(tf), 0);
    if (!s_clk_timer) s_clk_timer = lv_timer_create(clock_tick, 1000, NULL);
    clock_update(gi);
}

/* A tap on a button page: toggle at once (optimistic), HA confirms on the next poll */
static bool button_tap(lv_point_t p)
{
    int pg = s_page;
    if (pg >= PAGE_COUNT) return false;
    for (int i = 0; i < ROWS(pg); i++) {
        lv_area_t a;
        if (KIND(pg, i) != LAYOUT_BUTTONS || !s_btn[pg][i]) continue;
        lv_obj_get_coords(s_btn[pg][i], &a);
        if (p.x < a.x1 || p.x > a.x2 || p.y < a.y1 || p.y > a.y2) continue;
        ha_btn_state_t st = s_btn_st[pg][i];
        if (st == HA_BTN_UNAVAILABLE || s_layout.pages[pg].items[i].action != LAYOUT_ACT_TOGGLE) return true;
        if (st == HA_BTN_ON || st == HA_BTN_OFF) {
            s_btn_st[pg][i] = st == HA_BTN_ON ? HA_BTN_OFF : HA_BTN_ON;
            s_btn_pending[pg][i] = true;
            btn_paint(pg, i);
        } else {
            btn_flash(pg, i, BTN_ON_COLOR);
        }
        ha_client_press(pg, i);
        return true;
    }
    return false;   /* not on a button: other blocks handle the tap */
}

/* Network task: state of one button (a poll confirms or corrects a pending tap) */
static void ha_button_changed(int page, int row, ha_btn_state_t state, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_BUTTONS &&
        s_btn[page][row]) {
        s_btn_st[page][row] = state;
        s_btn_pending[page][row] = false;
        if (strcmp(lv_label_get_text(s_btn_name[page][row]), name)) lv_label_set_text(s_btn_name[page][row], name);
        btn_paint(page, row);
    }
    lvgl_port_unlock();
}

/* Network task: HA's answer to a tap; a refused toggle flips back and flashes red */
static void ha_button_pressed(int page, int row, bool ok)
{
    if (!lvgl_port_lock(0)) return;
    if (!ok && page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_BUTTONS &&
        s_btn[page][row]) {
        ha_btn_state_t st = s_btn_st[page][row];
        if (s_btn_pending[page][row]) s_btn_st[page][row] = st == HA_BTN_ON ? HA_BTN_OFF : HA_BTN_ON;
        s_btn_pending[page][row] = false;
        btn_paint(page, row);
        btn_flash(page, row, 0xE74C3C);
    }
    lvgl_port_unlock();
}

static void apply_temp_theme(bool light)
{
    lv_color_t fg = light ? lv_color_hex(0x1C1C1E) : lv_color_white();   /* page dots */
    lv_color_t sub = COL_SEC(light), val = COL_MAIN(light), unit = sub;
    for (int pg = 0; pg < LAYOUT_MAX_PAGES; pg++) {
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++) {
            if (!s_val[pg][i]) continue;
            lv_obj_set_style_text_color(s_name[pg][i], sub, 0);
            lv_obj_set_style_text_color(s_val[pg][i], val, 0);
            lv_obj_set_style_text_color(s_unit[pg][i], unit, 0);
        }
    }
    for (int pg = 0; pg < LAYOUT_MAX_PAGES; pg++)
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++)
            if (s_icon[pg][i] && pg < PAGE_COUNT && i < ROWS(pg) && KIND(pg, i) != LAYOUT_BUTTONS)
                lv_obj_set_style_img_recolor(s_icon[pg][i], sub, 0);
    for (s_gi = 0; s_gi < GRAPHS; s_gi++) {
        if (!s_chart) continue;
        lv_obj_set_style_text_color(s_g_name, sub, 0);
        lv_obj_set_style_text_color(s_g_val, val, 0);
        lv_obj_set_style_text_color(s_g_unit, unit, 0);
        lv_chart_set_series_color(s_chart, s_chart_ser, theme_col(light, THEME_PRIMARY, light ? 0x2D8EC7 : 0x0E6FA8));   /* like HA's sensor card */
    }
    s_gi = 0;
    for (int pg = 0; pg < LAYOUT_MAX_PAGES; pg++) {
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++) btn_paint(pg, i);
        for (int i = 0; i < LAYOUT_MAX_ROWS; i++) {
            int gi = GI(pg, i);
            if (s_clk_bg[gi]) lv_obj_set_style_bg_color(s_clk_bg[gi], COL_CARD(light), 0);
            if (s_clk_time[gi]) {
                lv_obj_set_style_text_color(s_clk_time[gi], val, 0);
                lv_obj_set_style_text_color(s_clk_small[gi], sub, 0);
            }
        }
    }
    if (s_page_title) lv_obj_set_style_text_color(s_page_title, val, 0);
    for (int pg = 0; pg < PAGE_COUNT; pg++)
        for (int i = 0; i < ROWS(pg); i++) {
            if (KIND(pg, i) == LAYOUT_GAUGE && s_gz_val[pg][i]) {
                lv_obj_set_style_text_color(s_gz_val[pg][i], val, 0);
                lv_obj_set_style_text_color(s_gz_unit[pg][i], sub, 0);
                lv_obj_set_style_text_color(s_gz_name[pg][i], sub, 0);
                lv_obj_set_style_arc_color(s_gz_arc[pg][i], sub, LV_PART_MAIN);
            }
            if (KIND(pg, i) == LAYOUT_THERMOSTAT) th_paint(pg, i);
            if (KIND(pg, i) == LAYOUT_MEDIA) med_paint(pg, i);
            if (KIND(pg, i) == LAYOUT_LIGHT) lt_paint(pg, i);
            if (KIND(pg, i) == LAYOUT_ALARM) al_paint(pg, i);
            if (KIND(pg, i) == LAYOUT_GLANCE || KIND(pg, i) == LAYOUT_ENTITIES) {
                if (s_gl_name[pg][i]) lv_obj_set_style_text_color(s_gl_name[pg][i], sub, 0);
                if (s_gl_state[pg][i]) lv_obj_set_style_text_color(s_gl_state[pg][i], val, 0);
            }
        }
    if (s_status_bg) lv_obj_set_style_bg_color(s_status_bg, BSP_EPAPER ? lv_color_white() : lv_color_hex(light ? 0xEEF1F4 : 0x14181C), 0);
    if (s_title_icon) lv_obj_set_style_img_recolor(s_title_icon, val, 0);
    /* weather cards: text colours and the icon (its shapes are coloured per theme) */
    for (int pg = 0; pg < PAGE_COUNT; pg++)
        for (int i = 0; i < ROWS(pg); i++) {
            if (KIND(pg, i) != LAYOUT_WEATHER || !s_wx_temp[pg][i]) continue;
            lv_obj_t *l[] = { s_wx_cond[pg][i], s_wx_temp[pg][i], s_wx_name[pg][i], s_wx_unit[pg][i], s_wx_hum[pg][i] };
            for (int k = 0; k < 5; k++) lv_obj_set_style_text_color(l[k], k < 2 ? val : sub, 0);   /* condition, temperature */
            if (s_wx_last[pg][i][0]) wx_draw_icon(s_wx_icon[pg][i], lv_obj_get_width(s_wx_icon[pg][i]), s_wx_last[pg][i]);
            wx_draw_forecast(pg, i);
        }
    for (int pg = 0; pg < PAGE_COUNT; pg++)   /* calendar cards: redrawn in the new colours */
        for (int i = 0; i < ROWS(pg); i++)
            if (KIND(pg, i) == LAYOUT_CALENDAR) cal_draw(pg, i);
            else if (KIND(pg, i) == LAYOUT_TODO) todo_draw(pg, i);
    for (int pg = 0; pg < PAGE_COUNT; pg++) {
        if (!s_dot[pg]) continue;
        lv_obj_set_style_bg_color(s_dot[pg], pg == s_page ? fg : lv_color_hex(light ? 0xAEB4BE : 0x4A5058), 0);
    }
}

static void strip_anim_x(void *obj, int32_t x) { lv_obj_set_x(obj, x); }

static void value_select(int g);
/* The shown page, saved once it has stayed for a few seconds (no flash write per swipe) */
static void page_save_cb(lv_timer_t *t)
{
    lv_timer_pause(t);
    nvs_handle_t nv;
    uint8_t old = 0xFF;
    if (nvs_open("ui", NVS_READWRITE, &nv) != ESP_OK) return;
    if (nvs_get_u8(nv, "page", &old) != ESP_OK || old != s_page) {
        nvs_set_u8(nv, "page", (uint8_t)s_page);
        nvs_commit(nv);
    }
    nvs_close(nv);
    /* to HA too, but not every slide of presentation mode */
    if (!s_pres_on && s_page != s_ha_page) {
        s_ha_page = s_page;
        ha_client_set_nav(s_dash_path, s_view_path, s_page);
    }
}

static void show_page(int page)
{
    value_select(-1);
    if (!PAGE_COUNT || !s_strip) return;
    if (page < 0) page = 0;                       /* no wrap-around: stop at either end */
    if (page >= PAGE_COUNT) page = PAGE_COUNT - 1;
    s_page = page;
    title_update();
    static lv_timer_t *save;
    if (!save) save = lv_timer_create(page_save_cb, 5000, NULL);
    lv_timer_reset(save);
    lv_timer_resume(save);
#ifndef BSP_PAGE_ANIM_MS
#define BSP_PAGE_ANIM_MS 200
#endif
    if (BSP_PAGE_ANIM_MS == 0) {   /* slow display: one frame to the new page beats a stuttering slide */
        lv_anim_del(s_strip, strip_anim_x);
        lv_obj_set_x(s_strip, -s_page * PAGE_W);
    } else {
        lv_anim_t a;
        lv_anim_init(&a);
        lv_anim_set_var(&a, s_strip);
        lv_anim_set_exec_cb(&a, strip_anim_x);
        lv_anim_set_values(&a, lv_obj_get_x(s_strip), -s_page * PAGE_W);
        lv_anim_set_time(&a, BSP_PAGE_ANIM_MS);
        lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
        lv_anim_start(&a);
    }
    apply_temp_theme(s_light);
    pic_report();
}

/* Network task: new value for one sensor */
static void ha_sensor_changed(int page, int row, const char *value, const char *unit, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_GAUGE && s_gz_val[page][row])
        gauge_update(page, row, value, unit, name);
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && (KIND(page, row) == LAYOUT_GLANCE || KIND(page, row) == LAYOUT_ENTITIES))
        glance_update(page, row, value, unit, name);
    if (page >= 0 && page < PAGE_COUNT && row >= 0 && row < ROWS(page) && KIND(page, row) == LAYOUT_VALUES && s_val[page][row]) {
        lv_label_set_text(s_val[page][row], value);
        lv_label_set_text(s_unit[page][row], unit);
        {   /* the whole card width: the value is never cut for the icon's sake */
            lv_area_t b;
            graph_block(GI(page, row), &b);
            TILE_CTX(page, row);
            fit_value(s_val[page][row], s_unit[page][row], lv_area_get_width(&b) - 8);
        }
        if (strncmp(s_full[page][row], name, 31)) {
            snprintf(s_full[page][row], sizeof(s_full[page][row]), "%s", name);
            page_names_update(page);
        }
        place_value(page, row);
    }
    lvgl_port_unlock();
}

/* Network task: graph page value, or a fresh set of history points */
static void graph_value_pos(lv_coord_t *cx, lv_coord_t *y);
static void ha_graph_changed(int graph, int row, const char *latest, const char *unit, const char *name,
                             const float *pts, int n, int64_t end, int hours, bool zero_based)
{
    if (!lvgl_port_lock(0)) return;
    if (graph < 0 || graph >= PAGE_COUNT || row < 0 || row >= ROWS(graph) || KIND(graph, row) != LAYOUT_GRAPH) {
        lvgl_port_unlock();
        return;
    }
    s_gi = GI(graph, row);
    if (!s_chart) { lvgl_port_unlock(); return; }
    (void)hours; (void)end; (void)zero_based;
    if (name && strncmp(s_full[graph][row], name, 31)) {
        snprintf(s_full[graph][row], sizeof(s_full[graph][row]), "%s", name);
        page_names_update(graph);
        s_gi = GI(graph, row);
    }
    if (latest) {
        char v[24];                       /* portrait: whole numbers only (rounded) */
        char *e;
        double x = strtod(latest, &e);
        if (!s_landscape && e != latest && !*e && strchr(latest, '.')) {
            snprintf(v, sizeof(v), "%.0f", x);
            if (!strcmp(v, "-0")) strcpy(v, "0");
            latest = v;
        }
        lv_label_set_text(s_g_val, latest);
        lv_label_set_text(s_g_unit, unit ? unit : "");
        TEXT_STEP0();
        fit_value(s_g_val, s_g_unit, name_max_w(graph, row));   /* clear of the icon */
        place_graph_value();
    }
    if (pts) {
        /* Gaussian smoothing, width HA_GRAPH_SMOOTHING points (0 = none); keeps short spikes visible */
#define SMOOTH_MAX 30
        const int SMOOTH_R = LV_MIN((int)(HA_GRAPH_SMOOTHING * 3 + 0.999f), SMOOTH_MAX);  /* reaches 3 sigma */
        static float w[2 * SMOOTH_MAX + 1];
        if (w[SMOOTH_R] == 0)
            for (int k = -SMOOTH_R; k <= SMOOTH_R; k++)
                w[k + SMOOTH_R] = HA_GRAPH_SMOOTHING > 0
                    ? expf(-(float)(k * k) / (2 * HA_GRAPH_SMOOTHING * HA_GRAPH_SMOOTHING)) : 1;
        static float sm[HA_GRAPH_POINTS];
        float mx = -INFINITY, mn = INFINITY;
        for (int i = 0; i < n && i < HA_GRAPH_POINTS; i++) {
            sm[i] = NAN;
            if (isnan(pts[i])) continue;
            float sum = 0, ws = 0;
            for (int k = -SMOOTH_R; k <= SMOOTH_R; k++) {
                int j = i + k;
                if (j < 0 || j >= n || isnan(pts[j])) continue;
                sum += w[k + SMOOTH_R] * pts[j];
                ws += w[k + SMOOTH_R];
            }
            sm[i] = sum / ws;
            if (sm[i] > mx) mx = sm[i];
            if (sm[i] < mn) mn = sm[i];
        }
        if (isinf(mx)) { mx = 1; mn = 0; }      /* no data yet */
        /* floor: the card's limits.min, else the smallest value shown; top: the peak
         * rounded up to a nice step (about a quarter of the range), with a little headroom */
        float cmin = s_layout.pages[graph].items[row].min;
        float bot = isnan(cmin) ? mn : cmin;
        float step = nice_ceil(LV_MAX(mx - bot, 0.4f) / 4);
        float top = ceilf(mx / step) * step;
        if (top - mx < step * 0.1f) top += step;
        if (top <= bot) top = bot + step;
        /* the chart holds 16-bit values: bot..top as 0..CHART_RES, finer than a pixel whatever the unit
         * (tenths made 0.1-steps stairs on a small range, and overflow on kW-sized values) */
#define CHART_RES 10000
        lv_chart_set_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 0, CHART_RES);
        /* resample the n smoothed points onto the chart's (fewer) points */
        int cnt = lv_chart_get_point_count(s_chart);
        n = LV_MIN(n, HA_GRAPH_POINTS);
        for (int c = 0; c < cnt; c++) {
            float x = cnt > 1 ? (float)c * (n - 1) / (cnt - 1) : 0;
            int i0 = (int)x, i1 = LV_MIN(i0 + 1, n - 1);
            float f = x - i0, v;
            if (isnan(sm[i0])) v = sm[i1];
            else if (isnan(sm[i1])) v = sm[i0];
            else v = sm[i0] + (sm[i1] - sm[i0]) * f;
            lv_chart_set_value_by_id(s_chart, s_chart_ser, c, isnan(v) ? LV_CHART_POINT_NONE
                                    : (lv_coord_t)lroundf(LV_CLAMP(0.0f, (v - bot) / (top - bot), 1.0f) * CHART_RES));
        }
        lv_chart_refresh(s_chart);
    }
    lvgl_port_unlock();
}

static float nice_ceil(float x)
{
    if (x <= 0) return 1;
    float mag = powf(10, floorf(log10f(x)));
    static const float steps[] = {1, 2, 2.5f, 5, 10};
    for (int i = 0; i < 5; i++) if (steps[i] * mag >= x) return steps[i] * mag;
    return 10 * mag;
}

/* Area of graph gi on its page: graphs stacked, in both orientations. The whole
 * card: panels, pictures, charts (graph_block: where its text goes) */
static void card_block(int gi, lv_area_t *a)
{
#if LAYOUT_GRID
    {
        const grid_block_t *b = &s_blk[GPG(gi)][GROW(gi)];
        if (b->shown) { a->x1 = b->x1; a->y1 = TOP_M + b->y1; a->x2 = b->x2; a->y2 = TOP_M + b->y2; }
        else {   /* cut off: far below the page (clipped, never hit by a tap) */
            a->x1 = 0; a->x2 = SCR_W - 1; a->y1 = 4 * SCR_H; a->y2 = 5 * SCR_H - 1;
        }
        return;
    }
#endif
    int pg = GPG(gi), r = GROW(gi), n = LV_MAX(ROWS(pg), 1);
    lv_coord_t top = TOP_M, bottom = SCR_H - BOTTOM_M;
    lv_coord_t h = (bottom - top) / n;
    a->x1 = 0; a->x2 = SCR_W - 1; a->y1 = top + r * h; a->y2 = a->y1 + h - 1;
}

/* Where a card's text and controls go: its block, but in a rounded screen corner pulled in from
 * the side edge as far as the arc reaches at the card's first (or last) text row, less the
 * margin the content keeps anyway. Cards off the corners get their whole block. */
static void graph_block(int gi, lv_area_t *a)
{
    card_block(gi, a);
#if LAYOUT_GRID && BSP_CORNER_R
    const int top = a->y1 - TOP_M + GRAPH_Y;
    /* a graph's text is at its top only: its curve may run into a bottom corner */
    const int bottom = KIND(GPG(gi), GROW(gi)) == LAYOUT_GRAPH ? SCR_H : SCR_H - 1 - BOTTOM_M - a->y2 + GRAPH_Y;
    const int dx = LV_MAX(grid_corner_dx(BSP_CORNER_R, top), grid_corner_dx(BSP_CORNER_R, bottom)) - TEXT_PAD / 2;
    if (dx <= 0) return;
    if (a->x1 <= 0) a->x1 += dx;
    if (a->x2 >= SCR_W - 1) a->x2 -= dx;
#endif
}

/* Each graph block: name at the top, value below it, chart under both */
static void graph_name_pos(lv_coord_t *cx, lv_coord_t *y)
{
    lv_area_t b;
    graph_block(s_gi, &b);
    *cx = b.x1 + GRAPH_X;
    *y = b.y1 + GRAPH_Y;
}

static void graph_value_pos(lv_coord_t *cx, lv_coord_t *y)
{
    graph_name_pos(cx, y);
    *y += ((const lv_font_t *)NFONT)->line_height + 2;
}

static void place_graph_value(void)
{
    lv_coord_t cx, y;
    int g = s_gi;
    bool crisp = s_crisp[g];
    crisp_off(g);
    graph_value_pos(&cx, &y);
    place_pair(s_g_val, s_g_unit, cx, y, true);
    if (s_g_name) page_relayout(GPG(s_gi));
    if (crisp && s_g_name) crisp_on(g);
}

/* Fills the area under each line segment down to the chart's bottom edge, in the line's
 * colour at low opacity; the chart background stays transparent. */
static void chart_fill_cb(lv_event_t *e)
{
    lv_obj_draw_part_dsc_t *d = lv_event_get_draw_part_dsc(e);
    if (d->part != LV_PART_ITEMS || d->type != LV_CHART_DRAW_PART_LINE_AND_POINT || !d->p1 || !d->p2) return;
    lv_obj_t *chart = lv_event_get_target(e);
    lv_area_t a;
    lv_obj_get_coords(chart, &a);
    lv_coord_t bottom = a.y2 - lv_obj_get_style_pad_bottom(chart, 0);
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = d->line_dsc ? d->line_dsc->color : lv_color_hex(0x18BCF2);
    r.bg_opa = s_light ? LV_OPA_20 : 41;   /* about 20 % / 16 %, like HA's sensor card */
    r.border_width = 0;
    r.radius = 0;
    /* one column per pixel from p1 up to (not including) p2: neighbouring segments never
     * overlap, so no darker seams where antialiased polygon edges met */
    lv_coord_t x1 = d->p1->x, x2 = d->p2->x, y1 = d->p1->y, y2 = d->p2->y;
    if (x2 <= x1) return;
    for (lv_coord_t x = x1; x < x2; x++) {
        lv_coord_t y = y1 + (lv_coord_t)((int32_t)(y2 - y1) * (x - x1) / (x2 - x1));
        if (y >= bottom) continue;
        lv_area_t col = { x, y, x, bottom };
        lv_draw_rect(d->draw_ctx, &r, &col);
    }
}

static lv_obj_t *make_page(int pg)
{
    lv_obj_t *page = lv_obj_create(s_strip);
    lv_obj_remove_style_all(page);
    lv_obj_set_size(page, PAGE_W, SCR_H);
    lv_obj_set_pos(page, pg * PAGE_W, 0);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    return page;
}

static void create_graph(lv_obj_t *page)
{
    TEXT_STEP0();
    /* name on top, value (unit beside it) below, chart filling the rest of the block */
    lv_coord_t cx, y, ny;
    graph_value_pos(&cx, &y);
    graph_name_pos(&cx, &ny);
    s_g_val = lv_label_create(page);
    lv_label_set_text(s_g_val, "--");
    lv_obj_set_style_text_font(s_g_val, VFONT, 0);
    s_g_unit = lv_label_create(page);
    lv_label_set_text(s_g_unit, "");
    lv_obj_set_style_text_font(s_g_unit, UFONT, 0);
    lv_obj_set_style_text_opa(s_g_unit, LV_OPA_COVER, 0);
    place_graph_value();
    s_g_name = lv_label_create(page);
    const layout_item_t *it = &s_layout.pages[GPG(s_gi)].items[GROW(s_gi)];
    lv_obj_set_style_text_font(s_g_name, NFONT, 0);
    snprintf(s_full[GPG(s_gi)][GROW(s_gi)], 32, "%.31s", it->name[0] ? it->name : it->entity);
    (void)ny;
    if (icon_slot(GPG(s_gi), GROW(s_gi))) {
        icon_create(page, GPG(s_gi), GROW(s_gi), icon_color(), graph_icon_sz(s_gi));
        icon_place(GPG(s_gi), GROW(s_gi));
    }

    /* line chart below the value to the bottom of the block, no axes or grid */
    lv_area_t b;
    card_block(s_gi, &b);
    s_chart = lv_chart_create(page);
    lv_coord_t top = y + ((const lv_font_t *)VFONT)->line_height + 2;
    lv_obj_set_size(s_chart, lv_area_get_width(&b), LV_MAX(b.y2 + 1 - top, 10));
    lv_obj_set_pos(s_chart, b.x1, top);
    lv_obj_clear_flag(s_chart, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(s_chart, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(s_chart, 0, 0);
    lv_obj_set_style_radius(s_chart, 0, 0);
    lv_obj_set_style_pad_all(s_chart, 2, 0);
    lv_chart_set_div_line_count(s_chart, 0, 0);
    lv_chart_set_type(s_chart, LV_CHART_TYPE_LINE);
    /* fewer points than pixels: at one point per pixel LVGL draws plain vertical strokes,
     * without antialiasing or the fill underneath */
    lv_chart_set_point_count(s_chart, LV_MIN(HA_GRAPH_POINTS, (lv_obj_get_style_width(s_chart, 0) - 4) / 2));
    lv_chart_set_range(s_chart, LV_CHART_AXIS_PRIMARY_Y, 0, 10);
    lv_obj_set_style_line_width(s_chart, HA_GRAPH_LINE_WIDTH, LV_PART_ITEMS);
    lv_obj_set_style_line_rounded(s_chart, true, LV_PART_ITEMS);   /* round joints */
    lv_obj_set_style_size(s_chart, 0, LV_PART_INDICATOR);          /* no point markers */
    s_chart_ser = lv_chart_add_series(s_chart, lv_color_hex(0x18BCF2), LV_CHART_AXIS_PRIMARY_Y);
    lv_obj_add_event_cb(s_chart, chart_fill_cb, LV_EVENT_DRAW_PART_BEGIN, NULL);
    lv_chart_set_all_value(s_chart, s_chart_ser, LV_CHART_POINT_NONE);
}


/* Loading screen (no pages yet): what is wrong, and a way back to the setup portal */
static lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_color_t color);
static lv_obj_t *s_load_err;          /* its error text, or NULL when not shown */
static char s_last_errors[640];       /* the network task's last error list */

/* The gist of one error line ("<path>: <cause>"): the cause, in words where known */
static void err_gist(const char *line, size_t len, char *out, size_t n)
{
    const char *c = line;
    for (const char *p = line; p + 1 < line + len; p++)
        if (p[0] == ':' && p[1] == ' ') c = p + 2;          /* after the last ": " */
    int cl = (int)(line + len - c);
    static const struct { const char *cause, *text; } map[] = {
        {"HTTP 401", "Home Assistant rejected the access token"},
        {"HTTP 403", "Home Assistant rejected the access token"},
        {"ESP_ERR_HTTP_CONNECT", "Can't reach Home Assistant (check the URL)"},
        {"ESP_ERR_HTTP_EAGAIN", "Home Assistant doesn't answer"},
        {"ESP_ERR_HTTP_FETCH_HEADER", "Home Assistant doesn't answer"},
        {"connection failed", "Can't reach Home Assistant (check the URL)"},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); i++)
        if ((int)strlen(map[i].cause) == cl && !strncmp(c, map[i].cause, cl)) { snprintf(out, n, "%s", map[i].text); return; }
    snprintf(out, n, "%.*s", cl, c);
}

/* Must be called with the LVGL lock held */
static void load_err_update(void)
{
    if (!s_load_err) return;
    if (!s_last_errors[0]) {
        if (s_offline_state) lv_label_set_text_fmt(s_load_err, "Connecting to Wi-Fi \"%s\"...", prov_ssid());
        else lv_label_set_text(s_load_err, "");
        return;
    }
    char out[256] = "", g[96];             /* each different cause once, at most 3 */
    int shown = 0;
    for (const char *p = s_last_errors; *p && shown < 3; ) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        err_gist(p, len, g, sizeof(g));
        if (g[0] && !strstr(out, g)) {
            size_t o = strlen(out);
            snprintf(out + o, sizeof(out) - o, "%s%s", o ? "\n" : "", g);
            shown++;
        }
        p += len + (e ? 1 : 0);
    }
    lv_label_set_text(s_load_err, out);
}

static void setup_btn_cb(lv_event_t *e)
{
    prov_request_portal(NULL);
    esp_restart();
}

#if LAYOUT_GRID
/* A heading card after the first: a one-row label, left-aligned, with its icon */
static void create_heading(lv_obj_t *page, int pg, int i)
{
    lv_area_t b;
    graph_block(GI(pg, i), &b);
    const layout_item_t *it = &s_layout.pages[pg].items[i];
    lv_coord_t x = b.x1 + TEXT_PAD, cy = (b.y1 + b.y2 + 1) / 2;
    if (it->icon[0] && it->icon[0] != '-' && icon_bitmap(it->icon)) {
        snprintf(s_icon_name[pg][i], sizeof(s_icon_name[pg][i]), "%s", it->icon);
        icon_create(page, pg, i, COL_SEC(s_light), ICON_SIZE);
        if (s_icon[pg][i]) lv_obj_set_pos(s_icon[pg][i], x, cy - ICON_SIZE / 2);
        x += ICON_SIZE + ICON_GAP;
    }
    lv_obj_t *l = lv_label_create(page);
    lv_obj_set_style_text_font(l, &lv_font_latin_16, 0);
    lv_obj_set_style_text_color(l, COL_SEC(s_light), 0);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_size(l, LV_MAX(b.x2 - TEXT_PAD - x, 20), lv_font_latin_16.line_height);
    lv_label_set_text(l, it->name);
    lv_obj_set_pos(l, x, cy - lv_font_latin_16.line_height / 2);
}
#endif

static void create_pages(lv_obj_t *scr)
{
    s_load_err = NULL;
    if (!PAGE_COUNT) {   /* nothing from HA or the cache yet */
        lv_color_t text = s_light ? lv_color_hex(0x1C1C1E) : lv_color_white();
        lv_obj_t *box = lv_obj_create(scr);
        lv_obj_remove_style_all(box);
        lv_obj_set_size(box, LV_PCT(100), LV_PCT(100));
        lv_obj_set_style_pad_all(box, 10, 0);
        lv_obj_set_style_pad_row(box, 10, 0);
        lv_obj_set_flex_flow(box, LV_FLEX_FLOW_COLUMN);
        lv_obj_set_flex_align(box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
        lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(box, LV_OBJ_FLAG_EVENT_BUBBLE);   /* the config panel's edge swipe */
        lv_obj_t *l = lv_label_create(box);
        lv_label_set_text(l, "Loading...");
        lv_obj_set_style_text_font(l, &lv_font_latin_16, 0);
        lv_obj_set_style_text_color(l, text, 0);
        s_load_err = lv_label_create(box);
        lv_obj_set_width(s_load_err, LV_PCT(100));
        lv_obj_set_flex_grow(s_load_err, 0);
        lv_label_set_long_mode(s_load_err, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_max_height(s_load_err, SCR_H / 2, 0);
        lv_obj_set_style_text_font(s_load_err, &lv_font_latin_16, 0);
        lv_obj_set_style_text_align(s_load_err, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_color(s_load_err, lv_color_hex(s_light ? 0x8E0E0E : 0xE74C3C), 0);
        load_err_update();
        lv_obj_t *b = make_button(box, "Setup", lv_color_hex(s_light ? 0x2C3440 : 0x5E5E6E));
        lv_obj_add_event_cb(b, setup_btn_cb, LV_EVENT_CLICKED, NULL);
        s_strip = NULL;
        s_page_title = NULL;
        return;
    }
    s_strip = lv_obj_create(scr);
    lv_obj_remove_style_all(s_strip);
    lv_obj_set_size(s_strip, PAGE_W * PAGE_COUNT, SCR_H);
    lv_obj_set_pos(s_strip, 0, 0);
    lv_obj_clear_flag(s_strip, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);

#if LAYOUT_GRID
    blocks_compute();
#endif
    for (int pg = 0; pg < PAGE_COUNT; pg++) {
        lv_obj_t *page = make_page(pg);
        for (int i = 0; i < ROWS(pg); i++) {   /* one block per card, any mix of kinds */
            const layout_item_t *it = &s_layout.pages[pg].items[i];
#if LAYOUT_GRID
            if (it->kind == LAYOUT_HEADING) { if (ITEM_SHOWN(pg, i)) create_heading(page, pg, i); continue; }
#endif
            if (it->kind == LAYOUT_GRAPH) { s_gi = GI(pg, i); create_graph(page); continue; }
            if (it->kind == LAYOUT_BUTTONS) { create_button(page, pg, i); continue; }
            if (it->kind == LAYOUT_CLOCK) { create_clock(page, pg, i); continue; }
            if (it->kind == LAYOUT_PICTURE) { create_picture(page, pg, i); continue; }
            if (it->kind == LAYOUT_WEATHER) { create_weather(page, pg, i); continue; }
            if (it->kind == LAYOUT_GAUGE) { create_gauge(page, pg, i); continue; }
            if (it->kind == LAYOUT_GLANCE) { create_glance(page, pg, i); continue; }
            if (it->kind == LAYOUT_ENTITIES) { create_entity_row(page, pg, i); continue; }
            if (it->kind == LAYOUT_THERMOSTAT) { create_thermostat(page, pg, i); continue; }
            if (it->kind == LAYOUT_MEDIA) { create_media(page, pg, i); continue; }
            if (it->kind == LAYOUT_LIGHT) { create_light(page, pg, i); continue; }
            if (it->kind == LAYOUT_ALARM) { create_alarm(page, pg, i); continue; }
            if (it->kind == LAYOUT_CALENDAR) { create_calendar(page, pg, i); cal_draw(pg, i); continue; }
            if (it->kind == LAYOUT_TODO) { create_todo(page, pg, i); todo_draw(pg, i); continue; }
            lv_coord_t cx, y;
#if LAYOUT_GRID
            {
                lv_area_t b;
                graph_block(GI(pg, i), &b);
                s_step[pg][i] = grid_text_step(lv_area_get_width(&b), lv_area_get_height(&b), 120, 64);
            }
#endif
            value_pos(pg, i, &cx, &y);
            s_name[pg][i] = lv_label_create(page);
            lv_obj_set_style_text_font(s_name[pg][i], NFONT, 0);
            snprintf(s_full[pg][i], sizeof(s_full[pg][i]), "%.31s", it->name[0] ? it->name : it->entity);
            (void)cx; (void)y;
            /* value centred on the page; unit placed right next to it */
            s_val[pg][i] = lv_label_create(page);
            lv_label_set_text(s_val[pg][i], "--");
            lv_obj_set_style_text_font(s_val[pg][i], VFONT, 0);
            s_unit[pg][i] = lv_label_create(page);
            lv_label_set_text(s_unit[pg][i], "");
            lv_obj_set_style_text_font(s_unit[pg][i], UFONT, 0);
            lv_obj_set_style_text_opa(s_unit[pg][i], LV_OPA_COVER, 0);
            place_value(pg, i);
            if (icon_slot(pg, i)) { icon_create(page, pg, i, icon_color(), TILE_ICON_SIZE(pg, i)); icon_place(pg, i); }
        }
        page_names_update(pg);
    }
    s_gi = 0;

    /* Page dots, centred at the bottom (no background); fixed on the screen, not part of the
     * strip, above the pages (which run under them) */
    const lv_coord_t d = 6, gap = 10;   /* dot 20 % smaller than the original 8 px */
    lv_coord_t total = PAGE_COUNT * d + (PAGE_COUNT - 1) * gap;
    s_dots_box = lv_obj_create(scr);
    lv_obj_remove_style_all(s_dots_box);
    lv_obj_clear_flag(s_dots_box, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_dots_box, total + 16, d + 10);
    lv_obj_set_style_radius(s_dots_box, LV_RADIUS_CIRCLE, 0);
    lv_obj_align(s_dots_box, LV_ALIGN_BOTTOM_MID, 0, -(DOTS_H - d - 10) / 2);
    for (int pg = 0; pg < PAGE_COUNT; pg++) {
        s_dot[pg] = lv_obj_create(s_dots_box);
        lv_obj_remove_style_all(s_dot[pg]);
        lv_obj_set_size(s_dot[pg], d, d);
        lv_obj_set_style_radius(s_dot[pg], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(s_dot[pg], LV_OPA_COVER, 0);
        lv_obj_clear_flag(s_dot[pg], LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_pos(s_dot[pg], 8 + pg * (d + gap), 5);
    }
    dots_show();

    s_status_bg = lv_obj_create(scr);     /* above the pages, below title and status icons */
    lv_obj_remove_style_all(s_status_bg);
    lv_obj_clear_flag(s_status_bg, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_size(s_status_bg, SCR_W, STATUS_H + 4);
    /* 60 % transparent; e-paper: plain white, as it can't blend */
    lv_obj_set_style_bg_opa(s_status_bg, BSP_EPAPER ? LV_OPA_COVER : LV_OPA_40, 0);
    lv_obj_set_style_bg_color(s_status_bg, BSP_EPAPER ? lv_color_white() : lv_color_hex(s_light ? 0xEEF1F4 : 0x14181C), 0);
    s_page_title = lv_label_create(scr);
    lv_obj_set_style_text_font(s_page_title, &lv_font_latin_16, 0);
    lv_label_set_long_mode(s_page_title, LV_LABEL_LONG_DOT);   /* ends in "..." when too long */
    lv_obj_set_size(s_page_title, SCR_W - 10 - 52, lv_font_latin_16.line_height);   /* one line, short of the status icons */
    /* vertically centred on the status icons (HA dot centre is at y = 14 + 10/2) */
    s_title_icon = lv_img_create(scr);
    lv_obj_clear_flag(s_title_icon, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_img_recolor_opa(s_title_icon, LV_OPA_COVER, 0);
    /* centred on y = 19, like the Wi-Fi symbol and HA dot on the right */
    lv_obj_set_pos(s_title_icon, 8 + STATUS_PAD, STATUS_MID - TITLE_ICON / 2);
    title_update();
    apply_temp_theme(s_light);
}


/* ---- Tapped value grows (only the number; unit and name keep their size and move along) ----------- */
#define GROUPS     (LAYOUT_MAX_PAGES * LAYOUT_MAX_ROWS)   /* g = page * LAYOUT_MAX_ROWS + row */
#define ZOOM_BIG   ((uint16_t)(HA_ACTIVE_SCALE * 256 + 0.5f))   /* LVGL zoom: 256 = 100 % */
static int s_sel = -1;
static uint16_t s_zoom[GROUPS];
/* A grown value is drawn in a real font of its size once the animation ends (LVGL's scaling
 * of a rendered label looks washed out); s_base = its area in the normal font */
static lv_area_t s_base[GROUPS];
static const lv_font_t *s_base_font[GROUPS];   /* the normal font while s_crisp */
/* the clock font nearest to 1.6 x the normal one (digits and signs only) */
static const lv_font_t *big_font(const lv_font_t *base)
{
    static const lv_font_t *const F[] = { &lv_font_clock_24, &lv_font_clock_28, &lv_font_clock_32, &lv_font_clock_36,
        &lv_font_clock_40, &lv_font_clock_44, &lv_font_clock_48, &lv_font_clock_56, &lv_font_clock_64, &lv_font_clock_72 };
    int want = base->line_height * 16 / 10, best = 0;
    for (int k = 1; k < (int)(sizeof(F) / sizeof(F[0])); k++)
        if (LV_ABS(F[k]->line_height - want) < LV_ABS(F[best]->line_height - want)) best = k;
    return F[best];
}

/* o[0] = NULL when group g doesn't exist in the current layout */
static void group_objs(int g, lv_obj_t *o[3])
{
    int pg = g / LAYOUT_MAX_ROWS, row = g % LAYOUT_MAX_ROWS;
    o[0] = o[1] = o[2] = NULL;
    if (pg >= PAGE_COUNT || row >= ROWS(pg)) return;
    if (KIND(pg, row) == LAYOUT_GRAPH) {
        int gi = GI(pg, row);   /* index directly: s_gi belongs to the caller */
        o[0] = s_g_val_[gi]; o[1] = s_g_unit_[gi]; o[2] = s_g_name_[gi];
        return;
    }
    if (KIND(pg, row) == LAYOUT_GAUGE) {
        o[0] = s_gz_val[pg][row]; o[1] = s_gz_unit[pg][row]; o[2] = s_gz_name[pg][row];
        return;
    }
    if (KIND(pg, row) != LAYOUT_VALUES) return;   /* buttons and clocks don't grow */
    o[0] = s_val[pg][row]; o[1] = s_unit[pg][row]; o[2] = s_name[pg][row];
}

static int group_page(int g)
{
    return g / LAYOUT_MAX_ROWS;
}

/* Screen area covered by a group's first n labels (2 = value and unit, 3 = with name) */
static void group_area_n(int g, int n, lv_area_t *a)
{
    lv_obj_t *o[3];
    group_objs(g, o);
    lv_obj_get_coords(o[0], a);
    for (int i = 1; i < n; i++) {
        lv_area_t b;
        lv_obj_get_coords(o[i], &b);
        if (b.x1 < a->x1) a->x1 = b.x1;
        if (b.y1 < a->y1) a->y1 = b.y1;
        if (b.x2 > a->x2) a->x2 = b.x2;
        if (b.y2 > a->y2) a->y2 = b.y2;
    }
}

/* Tap area of a group: its labels; for a graph page also the chart, i.e. the whole block */
static void group_area(int g, lv_area_t *a)
{
    group_area_n(g, 3, a);
    int pg = group_page(g);
    if (pg < PAGE_COUNT && GROW(g) < ROWS(pg) && KIND(pg, GROW(g)) == LAYOUT_GRAPH && s_chart_[g]) {   /* g == GI(page, row) */
        lv_area_t c;
        lv_obj_get_coords(s_chart_[g], &c);
        a->x1 = LV_MIN(a->x1, c.x1);
        a->y1 = LV_MIN(a->y1, c.y1);
        a->x2 = LV_MAX(a->x2, c.x2);
        a->y2 = LV_MAX(a->y2, c.y2);
    }
}

/* Lay out every element on page pg for the current zoom levels. The active number grows
 * about its centre; its unit keeps its size and follows the number's right edge and
 * baseline; its name moves down to keep the gap. Neighbours move apart by the extra size
 * (rows up/down), and an element that would
 * cross the screen (or graph) edge is pushed back inside, so nothing gets cut off. */
static void page_relayout(int pg)
{
    int gs[LAYOUT_MAX_ROWS], n = 0;
    lv_obj_t *probe[3];
    for (int g = pg * LAYOUT_MAX_ROWS; g < (pg + 1) * LAYOUT_MAX_ROWS && g < GROUPS; g++) {
        group_objs(g, probe);
        if (probe[0]) gs[n++] = g;
    }
    lv_area_t va[LAYOUT_MAX_ROWS], ua[LAYOUT_MAX_ROWS], na[LAYOUT_MAX_ROWS];
    float f[LAYOUT_MAX_ROWS];
    lv_obj_t *o[LAYOUT_MAX_ROWS][3];
    for (int k = 0; k < n; k++) {
        group_objs(gs[k], o[k]);
        if (!o[k][0]) return;
        f[k] = ((s_zoom[gs[k]] ? s_zoom[gs[k]] : 256) - 256) / 256.0f;
        lv_area_t *ar[3] = {&va[k], &ua[k], &na[k]};
        for (int i = 0; i < 3; i++) {       /* untranslated positions */
            lv_obj_get_coords(o[k][i], ar[i]);
            lv_area_move(ar[i], -lv_obj_get_style_translate_x(o[k][i], 0), -lv_obj_get_style_translate_y(o[k][i], 0));
        }
        if (s_crisp[gs[k]]) va[k] = s_base[gs[k]];   /* lay out as the scaled normal-font value */
    }
    /* a page of only tiles keeps the old behaviour (rows/columns make room for a grown value);
     * on mixed pages every value stays inside its own block */
    bool pure = true;
    for (int i = 0; i < ROWS(pg); i++) pure &= KIND(pg, i) == LAYOUT_VALUES;
    bool cols = false;                    /* rows stay stacked in landscape too */
    lv_coord_t right_bound = SCR_W - 2;
    const lv_font_t *vf;
    for (int k = 0; k < n; k++) {
        /* push away from the neighbours' growth */
        float shift = 0;
        for (int j = 0; j < n && pure; j++) {
            if (j == k) continue;
            float ext = cols ? lv_area_get_width(&va[j]) * f[j] : lv_area_get_height(&va[j]) * f[j];
            shift += (j < k ? ext : -ext) / 2;
        }
        lv_coord_t tx = cols ? (lv_coord_t)shift : 0, ty = cols ? 0 : (lv_coord_t)shift;
        lv_coord_t w = lv_area_get_width(&va[k]), h = lv_area_get_height(&va[k]);
        lv_coord_t gw = (lv_coord_t)(w * f[k]), gh = (lv_coord_t)(h * f[k]);
        /* graphs: the value grows from its top-left corner (away from the name above it and
         * the status bar); rows: about its centre */
        bool corner = KIND(pg, GROW(gs[k])) == LAYOUT_GRAPH;
        lv_coord_t udx = corner ? gw : gw / 2;
        vf = s_crisp[gs[k]] ? s_base_font[gs[k]] : lv_obj_get_style_text_font(o[k][0], 0);   /* gauges: own size */
        lv_coord_t udy = (lv_coord_t)(((vf->line_height - vf->base_line) - (corner ? 0 : h / 2)) * f[k]);
        /* keep the whole element on screen */
        /* page-relative: the page may be anywhere on the strip (even off screen) */
        lv_area_t pa;
        lv_obj_get_coords(lv_obj_get_parent(o[k][0]), &pa);
        lv_coord_t left = LV_MIN(va[k].x1 - (corner ? 0 : gw / 2), na[k].x1) + tx - pa.x1;
        lv_coord_t right = LV_MAX(LV_MAX(va[k].x2 + (corner ? gw : gw / 2), ua[k].x2 + udx), na[k].x2) + tx - pa.x1;
        lv_coord_t lo = 2, hi = right_bound;
        if (!pure) {                      /* stay inside the card's block */
            lv_area_t blk;
            graph_block(gs[k], &blk);
            lo = blk.x1 + 2;
            hi = blk.x2 - 2;
        }
        if (right > hi) tx -= right - hi;
        else if (left < lo) tx += lo - left;
        lv_obj_set_style_transform_pivot_x(o[k][0], corner ? 0 : w / 2, 0);
        lv_obj_set_style_transform_pivot_y(o[k][0], corner ? 0 : h / 2, 0);
        if (s_crisp[gs[k]]) {
            /* big font, no scaling: put it where the scaled value would be (same baseline,
             * left edge for graphs, centre for tiles) */
            const lv_font_t *bf = lv_obj_get_style_text_font(o[k][0], 0);
            float z = 1 + f[k];
            lv_coord_t px = corner ? 0 : w / 2, py = corner ? 0 : h / 2;
            lv_coord_t sx1 = va[k].x1 + px - (lv_coord_t)(px * z), sy1 = va[k].y1 + py - (lv_coord_t)(py * z);
            lv_area_t ra;
            lv_obj_get_coords(o[k][0], &ra);
            lv_area_move(&ra, -lv_obj_get_style_translate_x(o[k][0], 0), -lv_obj_get_style_translate_y(o[k][0], 0));
            lv_coord_t want_x1 = corner ? sx1 : sx1 + ((lv_coord_t)(w * z) - lv_area_get_width(&ra)) / 2;
            lv_coord_t base_scaled = sy1 + (lv_coord_t)((vf->line_height - vf->base_line) * z);
            lv_coord_t base_real = ra.y1 + (bf->line_height - bf->base_line);
            lv_obj_set_style_transform_zoom(o[k][0], 256, 0);
            lv_obj_set_style_translate_x(o[k][0], want_x1 - ra.x1 + tx, 0);
            lv_obj_set_style_translate_y(o[k][0], base_scaled - base_real + ty, 0);
        } else {
            lv_obj_set_style_transform_zoom(o[k][0], (lv_coord_t)(256 + f[k] * 256 + 0.5f), 0);
            lv_obj_set_style_translate_x(o[k][0], tx, 0);
            lv_obj_set_style_translate_y(o[k][0], ty, 0);
        }
        lv_obj_set_style_translate_x(o[k][1], tx + udx, 0);
        lv_obj_set_style_translate_y(o[k][1], ty + udy, 0);
        lv_obj_set_style_translate_x(o[k][2], tx, 0);
        /* the name below a row moves down with the growing value; the graph name above stays */
        lv_obj_set_style_translate_y(o[k][2], corner ? 0 : ty + gh / 2, 0);
        /* a tile's icon moves with the growing value, out to its left */
        int pg_k = group_page(gs[k]), row_k = gs[k] % LAYOUT_MAX_ROWS;
        lv_obj_t *ic = !corner ? s_icon[pg_k][row_k] : NULL;
        if (ic) {
            lv_obj_set_style_translate_x(ic, tx - gw / 2, 0);
            lv_obj_set_style_translate_y(ic, ty, 0);
        }
    }
}

/* only number-like text: the big fonts are digits and signs */
static bool crisp_ok(const char *t)
{
    if (!t[0]) return false;
    for (; *t; t++) if (!strchr("0123456789.,-+%: ", *t)) return false;
    return true;
}

static void crisp_off(int g)
{
    if (g < 0 || !s_crisp[g]) return;
    lv_obj_t *o[3];
    group_objs(g, o);
    s_crisp[g] = false;
    if (o[0]) { lv_obj_set_style_text_font(o[0], s_base_font[g] ? s_base_font[g] : VFONT, 0); lv_obj_update_layout(o[0]); }
}

static void crisp_on(int g)
{
    lv_obj_t *o[3];
    group_objs(g, o);
    if (!o[0] || s_crisp[g] || !crisp_ok(lv_label_get_text(o[0]))) return;
    lv_obj_update_layout(o[0]);
    lv_obj_get_coords(o[0], &s_base[g]);   /* normal font, untranslated */
    lv_area_move(&s_base[g], -lv_obj_get_style_translate_x(o[0], 0), -lv_obj_get_style_translate_y(o[0], 0));
    s_base_font[g] = lv_obj_get_style_text_font(o[0], 0);
    lv_obj_set_style_text_font(o[0], big_font(s_base_font[g]), 0);
    lv_obj_update_layout(o[0]);
    s_crisp[g] = true;
    page_relayout(group_page(g));
}

static void group_zoom_cb(void *var, int32_t z)
{
    int g = (int)((uint16_t *)var - s_zoom);
    s_zoom[g] = (uint16_t)z;
    page_relayout(group_page(g));
    if (z == ZOOM_BIG && g == s_sel) crisp_on(g);   /* animation done: sharp text */
}

static void group_animate(int g, uint16_t to)
{
    crisp_off(g);                         /* animate the normal font */
    lv_anim_del(&s_zoom[g], group_zoom_cb);
    if (!s_zoom[g]) s_zoom[g] = 256;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, &s_zoom[g]);
    lv_anim_set_exec_cb(&a, group_zoom_cb);
    lv_anim_set_values(&a, s_zoom[g], to);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* Select group g (-1 = none): it grows, the previous one shrinks back */
static void value_select(int g)
{
    if (g == s_sel) return;
    int old = s_sel;
    s_sel = g;                            /* first: an animation applies its start value at once */
    if (old >= 0) group_animate(old, 256);
    if (g >= 0) group_animate(g, ZOOM_BIG);
}

static void value_tap(lv_point_t p);
/* screenshot tool: a tap without a finger */

/* A tap on the main screen: select the value under the finger, or none */
static void value_tap(lv_point_t p)
{
    if (s_view_pending) return;           /* the old view, held until the new one has its data */
    if (button_tap(p) || thermostat_tap(p) || media_tap(p) || light_tap(p) || todo_tap(p) || alarm_tap(p)) return;
    for (int g = 0; g < GROUPS; g++) {
        if (group_page(g) != s_page) continue;
        lv_obj_t *o[3];
        group_objs(g, o);
        if (!o[0]) continue;
        lv_area_t a;
        group_area(g, &a);
        if (p.x >= a.x1 - 8 && p.x <= a.x2 + 8 && p.y >= a.y1 - 8 && p.y <= a.y2 + 8) {
            value_select(g == s_sel ? -1 : g);   /* tapping the active one again deselects it */
            return;
        }
    }
    value_select(-1);
}

static lv_obj_t *make_button(lv_obj_t *parent, const char *text, lv_color_t color)
{
    lv_obj_t *btn = lv_btn_create(parent);
    lv_obj_add_flag(btn, LV_OBJ_FLAG_EVENT_BUBBLE);   /* swipes may start on a button */
    lv_obj_set_size(btn, 148, 46);
    lv_obj_set_style_bg_color(btn, color, 0);
    lv_obj_set_style_radius(btn, 12, 0);
    lv_obj_t *label = lv_label_create(btn);
    lv_label_set_text(label, text);
    lv_obj_set_style_text_font(label, &lv_font_latin_16, 0);
    lv_obj_center(label);
    return btn; /* no event callback: the buttons do nothing */
}

/* ---- Config panel: drops in from the top edge, swiped back up to close (issue #37).
 * A list of settings leads to detail screens; a swipe right or the header goes back. */
#define CFG_W        SCR_W
#define CFG_H        SCR_H
#define CFG_EDGE     24   /* a drag must start this close to the top edge to open */
#define CFG_HDR_H    CFG_PX(36)
/* Config panel and dashboard chooser text and touch sizes. A dense screen (AMOLED 1.8, ~320 ppi)
 * sets BSP_UI_SCALE in its bsp_board.h: bigger fonts and rows, as on the others in mm. */
#ifndef BSP_UI_SCALE
#define BSP_UI_SCALE 100   /* percent */
#endif
#define CFG_PX(v)    ((v) * BSP_UI_SCALE / 100)
#if BSP_UI_SCALE >= 130
#define CFG_F14      lv_font_latin_20
#define CFG_F16      lv_font_latin_22
#define CFG_F20      lv_font_latin_28
#define CFG_F22      lv_font_latin_28
#else
#define CFG_F14      lv_font_latin_14
#define CFG_F16      lv_font_latin_16
#define CFG_F20      lv_font_latin_20
#define CFG_F22      lv_font_latin_22
#endif
enum { CS_HOME, CS_DISPLAY, CS_PRES, CS_NIGHT, CS_FW, CS_DASH, CS_VIEW, CS_SCRTO, CS_NET, CS_COUNT };
static const char *const s_cfg_titles[CS_COUNT] = {
    "Settings", "Display", "Presentation", "Night", "Firmware", "Dashboard", "View", "Turn off", "Network"};
static const uint8_t s_cfg_parent[CS_COUNT] = {
    CS_HOME, CS_HOME, CS_HOME, CS_HOME, CS_HOME, CS_HOME, CS_HOME, CS_NIGHT, CS_HOME};
static lv_obj_t *s_cfg, *s_cfg_back, *s_cfg_title, *s_cfg_body;
static int s_cfg_scr = CS_HOME;        /* kept across rebuilds */
static char s_board_name[32];          /* from ha_setup, "" until known */
static void cfg_update(void);
static void cfg_show(int scr);
static void cfg_back(void);

/* ---- Presentation mode: cycle through the pages every s_pres_secs, wrapping at the end.
 * A touch pauses it (PRES_PAUSE_MS after the last touch, or one interval if longer), and it
 * never advances while the config panel is open. On/off and the interval are kept in NVS. */
#define PRES_PAUSE_MS 30000
static const uint16_t PRES_SECS[] = {5, 10, 15, 30, 60, 120, 300};
static uint32_t s_pres_last;          /* tick of the last advance or touch */
static lv_timer_t *s_pres_timer;
static bool s_cfg_open, s_paging, s_dragging;   /* defined below */

static bool s_pres_touched;          /* the last reset was a touch: wait at least PRES_PAUSE_MS */
static void pres_touch(void) { s_pres_last = lv_tick_get(); s_pres_touched = true; }

static void pres_timer_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_pres_on || s_cfg_open || PAGE_COUNT < 2 || s_paging || s_dragging) return;
    uint32_t wait = (uint32_t)s_pres_secs * 1000;
    if (s_pres_touched && wait < PRES_PAUSE_MS) wait = PRES_PAUSE_MS;
    if (lv_tick_elaps(s_pres_last) < wait) return;
    s_pres_last = lv_tick_get();
    s_pres_touched = false;
    show_page((s_page + 1) % PAGE_COUNT);
}

static void pres_save(void)
{
    nvs_handle_t nv;
    if (nvs_open("ui", NVS_READWRITE, &nv) != ESP_OK) return;
    nvs_set_u8(nv, "pres_on", s_pres_on);
    nvs_set_u16(nv, "pres_s", s_pres_secs);
    nvs_commit(nv);
    nvs_close(nv);
}

/* A local change: kept in NVS and sent to HA; polls under way don't undo it */
static void pres_changed(void)
{
    pres_save();
    s_pres_pending = true;
    ha_client_set_presentation(s_pres_on, s_pres_secs);
}

static void pres_toggle_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    s_pres_on = !s_pres_on;
    pres_touch();
    cfg_update();
    pres_changed();
}

static void pres_interval_cb(lv_event_t *e)
{
    if (s_swiped) return;
    s_pres_secs = PRES_SECS[(int)(intptr_t)lv_event_get_user_data(e)];
    pres_touch();
    cfg_update();
    pres_changed();
}

/* HA's values (LVGL task, via lv_async_call): packed as secs << 1 | on */
static void pres_apply(void *arg)
{
    int v = (int)(intptr_t)arg;
    bool on = v & 1;
    int secs = v >> 1;
    if (s_pres_pending) return;
    if (secs < 1) secs = s_pres_secs;
    if (on == s_pres_on && secs == s_pres_secs) return;
    if (on && !s_pres_on) pres_touch();
    s_pres_on = on;
    s_pres_secs = secs > 3600 ? 3600 : secs;
    cfg_update();
    pres_save();
}

/* Network task: presentation entities' state */
static void ha_pres_changed(bool on, int secs)
{
    if (!lvgl_port_lock(0)) return;
    if (!s_pres_pending) lv_async_call(pres_apply, (void *)(intptr_t)((secs << 1) | on));
    lvgl_port_unlock();
}
/* ---- Night mode and screen-off timeout (issue #17). screen_level() decides the backlight
 * from day/night brightness, idle time and presentation mode; a 1 s timer applies it. While
 * the screen is off, a transparent layer on top takes the touch that wakes it, so that touch
 * presses nothing. Settings are in NVS and mirrored to the optional HA helpers. */
static const uint16_t SCR_TO[] = {0, 10, 15, 30, 60, 120, 300, 600, 1800};   /* seconds */
static lv_obj_t *s_wake_layer;
static bool s_woken;             /* the last touch woke a screen that should be off */
static int s_level = -1;         /* backlight % last set */
static bool s_night_pending;     /* set here, not yet confirmed by HA */

static void screen_in_now(screen_in_t *out)
{
    screen_in_t in = {
        .normal_pct = s_boot_bri, .night_pct = s_night_pct, .night = s_night,
        .timeout_s = s_timeout_s, .presenting = s_pres_on && PAGE_COUNT > 1,
        .idle_ms = lv_disp_get_inactive_time(NULL), .woken = s_woken,
        .face_down = s_motion_wake && s_face_down, .saver = s_saver,
    };
    *out = in;
}

/* ---- Clock screensaver (issue #48): at the screen-off timeout, a dimmed clock with the date,
 * the first weather card's condition and the next calendar event instead of a dark screen.
 * A touch on it only ends it. LVGL task. */
static lv_obj_t *s_saver_layer, *s_sv_time, *s_sv_date, *s_sv_wx, *s_sv_ev;
static int s_sv_wx_key = -1, s_sv_cal_key = -1;   /* the card the data comes from: the first one */
static char s_sv_wx_text[48];
static cal_event_t s_sv_events[4];
static int s_sv_nev;

static void saver_weather(int key, const char *cond, const char *temp, const char *unit)
{
    if (s_sv_wx_key >= 0 && key > s_sv_wx_key) return;
    s_sv_wx_key = key;
    if (temp[0]) snprintf(s_sv_wx_text, sizeof(s_sv_wx_text), "%.24s, %.8s %.6s", cond, temp, unit);
    else snprintf(s_sv_wx_text, sizeof(s_sv_wx_text), "%.40s", cond);
}

static void saver_calendar(int key, const cal_event_t *ev, int n)
{
    if (s_sv_cal_key >= 0 && key > s_sv_cal_key) return;
    s_sv_cal_key = key;
    s_sv_nev = LV_MIN(n, (int)(sizeof(s_sv_events) / sizeof(s_sv_events[0])));
    memcpy(s_sv_events, ev, s_sv_nev * sizeof(*ev));
}

static void saver_label(lv_obj_t **l, const lv_font_t *f, lv_color_t c)
{
    *l = lv_label_create(s_saver_layer);
    lv_obj_set_style_text_font(*l, f, 0);
    lv_obj_set_style_text_color(*l, c, 0);
    lv_obj_set_style_text_align(*l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(*l, LV_PCT(92));
    lv_label_set_long_mode(*l, LV_LABEL_LONG_DOT);
    lv_label_set_text(*l, "");
}

static void saver_tap_cb(lv_event_t *e) { (void)e; lv_disp_trig_activity(NULL); screen_apply(); }
/* screenshot tool, 'S': what a touch does: wakes the screen, shows the status line and dots */
static void test_touch(void) { lv_disp_trig_activity(NULL); screen_apply(); dots_show(); }

static void saver_create(void)
{
    s_saver_layer = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_saver_layer);
    lv_obj_set_size(s_saver_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_saver_layer, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(s_saver_layer, LV_OPA_COVER, 0);
    lv_obj_set_flex_flow(s_saver_layer, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_saver_layer, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(s_saver_layer, 6, 0);
    lv_obj_add_flag(s_saver_layer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_saver_layer, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(s_saver_layer, saver_tap_cb, LV_EVENT_PRESSED, NULL);
    saver_label(&s_sv_time, &lv_font_clock_72, COL_MAIN(false));
    saver_label(&s_sv_date, &lv_font_latin_22, COL_SEC(false));
    saver_label(&s_sv_wx, &lv_font_latin_16, COL_SEC(false));
    saver_label(&s_sv_ev, &lv_font_latin_16, COL_SEC(false));
}

static void saver_update(void)
{
    char b[96];
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    bool synced = tm.tm_year >= 120;   /* no SNTP yet: no time to show */
    strftime(b, sizeof(b), "%H:%M", &tm);
    lv_label_set_text(s_sv_time, synced ? b : "--:--");
    {   /* the longest form that fits the label: "Wednesday, 25 November" doesn't even fit landscape */
        static const char *const FMT[] = { "%A, %d %B", "%a, %d %B", "%a, %d %b" };
        lv_coord_t w = lv_obj_get_content_width(s_sv_date);
        for (int k = 0; k < 3; k++) {
            strftime(b, sizeof(b), FMT[k], &tm);
            lv_point_t sz;
            lv_txt_get_size(&sz, b, &lv_font_latin_22, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
            if (sz.x <= w) break;
        }
    }
    lv_label_set_text(s_sv_date, synced ? b : "");
    lv_label_set_text(s_sv_wx, s_sv_wx_text);
    b[0] = 0;
    for (int k = 0; k < s_sv_nev && synced; k++) {   /* earliest first: the first not over yet */
        const cal_event_t *e = &s_sv_events[k];
        if (e->end <= now) continue;
        struct tm st;
        time_t t = (time_t)e->start;
        localtime_r(&t, &st);
        char when[24];
        bool today = st.tm_yday == tm.tm_yday && st.tm_year == tm.tm_year;
        if (e->start <= now) snprintf(when, sizeof(when), "Now");
        else if (e->all_day) strftime(when, sizeof(when), today ? "Today" : "%a", &st);
        else strftime(when, sizeof(when), today ? "%H:%M" : "%a %H:%M", &st);
        snprintf(b, sizeof(b), "%s  %.60s", when, e->summary);
        break;
    }
    lv_label_set_text(s_sv_ev, b);
}

static int screen_level_now(void)
{
    screen_in_t in;
    screen_in_now(&in);
    return screen_level(&in);
}

/* LVGL task */
static void screen_apply(void)
{
    int lv = screen_level_now();
    if (lv == 0) s_woken = false;
    if (lv != s_level) {
        ESP_LOGI(TAG, "backlight %d%%", lv);
        bsp_display_set_brightness((uint8_t)lv);
        s_level = lv;
    }
    if (s_saver_layer) {
        screen_in_t in;
        screen_in_now(&in);
        if (screen_saver(&in) && lv > 0) {
            saver_update();
            if (lv_obj_has_flag(s_saver_layer, LV_OBJ_FLAG_HIDDEN)) {
                int f = 0;                /* the largest clock font that fits this orientation's width */
                for (int k = CLOCK_N - 1; k >= 0; k--) if (clock_fits(k, 0, SCR_W * 9 / 10, 96)) { f = k; break; }
                lv_obj_set_style_text_font(s_sv_time, CLOCK_FONTS[f], 0);
                lv_obj_clear_flag(s_saver_layer, LV_OBJ_FLAG_HIDDEN);
                lv_obj_move_foreground(s_saver_layer);
            }
        } else lv_obj_add_flag(s_saver_layer, LV_OBJ_FLAG_HIDDEN);
    }
    if (s_wake_layer) {
        if (lv == 0) {   /* above the chooser / setup screens, which share the top layer */
            lv_obj_clear_flag(s_wake_layer, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(s_wake_layer);
        }
        else lv_obj_add_flag(s_wake_layer, LV_OBJ_FLAG_HIDDEN);
    }
}

/* A touch or the button while the screen is off: light it, report true (the input is used up) */
static bool screen_wake(void)
{
    lv_disp_trig_activity(NULL);
    if (s_level != 0) return false;
    s_woken = true;
    screen_apply();
    return true;
}

static void wake_layer_cb(lv_event_t *e) { (void)e; screen_wake(); }
static void screen_timer_cb(lv_timer_t *t) { (void)t; screen_apply(); }

/* ---- Touch feedback (issue #91): a translucent ripple on a tap, a fading line on a swipe.
 * One click-transparent layer under the saver/wake/notification layers; the marks come from
 * fixed pools, so a touch never allocates. */
#define TFX_RIPPLES 4
#define TFX_TRAIL   16
#define TFX_RIPPLE_MS 350
#define TFX_FADE_MS   400
#define TFX_OPA       LV_OPA_40
static lv_obj_t *s_tfx_layer;
static lv_obj_t *s_tfx_ripple[TFX_RIPPLES];
static lv_obj_t *s_tfx_seg[TFX_TRAIL];
static lv_point_t s_tfx_pts[TFX_TRAIL][2];
static int s_tfx_next_r, s_tfx_next_s;
static tfx_t s_tfx;

static lv_point_t s_tfx_ctr[TFX_RIPPLES];   /* each ripple's centre; its index is in the object's user data */
static void tfx_ripple_exec(void *o, int32_t v)   /* v: 0..100 */
{
    lv_obj_t *r = o;
    lv_point_t c = s_tfx_ctr[(intptr_t)lv_obj_get_user_data(r)];
    int d = 8 + v * 48 / 100;
    lv_obj_set_size(r, d, d);
    lv_obj_set_pos(r, c.x - d / 2, c.y - d / 2);
    lv_obj_set_style_bg_opa(r, TFX_OPA * (100 - v) / 100, 0);
}
static void tfx_fade_exec(void *o, int32_t v) { lv_obj_set_style_line_opa(o, v, 0); }
static void tfx_hide_cb(lv_anim_t *a) { lv_obj_add_flag(a->var, LV_OBJ_FLAG_HIDDEN); }

static void tfx_anim(lv_obj_t *o, lv_anim_exec_xcb_t exec, int32_t from, int32_t to, uint32_t ms)
{
    lv_anim_del(o, NULL);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, o);
    lv_anim_set_exec_cb(&a, exec);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_time(&a, ms);
    lv_anim_set_ready_cb(&a, tfx_hide_cb);
    lv_anim_start(&a);
}

static void tfx_hide_all(void)
{
    for (int i = 0; i < TFX_RIPPLES; i++) { lv_anim_del(s_tfx_ripple[i], NULL); lv_obj_add_flag(s_tfx_ripple[i], LV_OBJ_FLAG_HIDDEN); }
    for (int i = 0; i < TFX_TRAIL; i++)   { lv_anim_del(s_tfx_seg[i], NULL);    lv_obj_add_flag(s_tfx_seg[i], LV_OBJ_FLAG_HIDDEN); }
}

static void tfx_poll(lv_timer_t *t)
{
    (void)t;
    if (!s_show_touch || !lvgl_touch_indev) { s_tfx = (tfx_t){0}; return; }
    lv_point_t p = {0, 0};
    bool down = lvgl_touch_indev->proc.state == LV_INDEV_STATE_PRESSED;
    if (down) lv_indev_get_point(lvgl_touch_indev, &p);
    tfx_ev_t e = tfx_step(&s_tfx, down, p.x, p.y);
    lv_color_t col = COL_ACCENT(s_light);
    if (e.kind == TFX_TAP) {
        int i = s_tfx_next_r++ % TFX_RIPPLES;
        lv_obj_t *r = s_tfx_ripple[i];
        s_tfx_ctr[i] = (lv_point_t){e.x0, e.y0};
        lv_obj_clear_flag(r, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(r, col, 0);
        tfx_anim(r, tfx_ripple_exec, 0, 100, TFX_RIPPLE_MS);
    } else if (e.kind == TFX_SEG) {
        int i = s_tfx_next_s++ % TFX_TRAIL;
        lv_obj_t *l = s_tfx_seg[i];
        s_tfx_pts[i][0] = (lv_point_t){e.x0, e.y0};
        s_tfx_pts[i][1] = (lv_point_t){e.x1, e.y1};
        lv_line_set_points(l, s_tfx_pts[i], 2);
        lv_obj_set_style_line_color(l, col, 0);
        lv_obj_clear_flag(l, LV_OBJ_FLAG_HIDDEN);
        tfx_anim(l, tfx_fade_exec, TFX_OPA, LV_OPA_TRANSP, TFX_FADE_MS);
    }
}

static void touchfx_init(void)
{
    s_tfx_layer = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_tfx_layer);
    lv_obj_set_size(s_tfx_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_clear_flag(s_tfx_layer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < TFX_RIPPLES; i++) {
        lv_obj_t *r = lv_obj_create(s_tfx_layer);
        lv_obj_remove_style_all(r);
        lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(r, TFX_OPA, 0);
        lv_obj_clear_flag(r, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(r, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_user_data(r, (void *)(intptr_t)i);
        s_tfx_ripple[i] = r;
    }
    for (int i = 0; i < TFX_TRAIL; i++) {
        lv_obj_t *l = lv_line_create(s_tfx_layer);
        lv_obj_remove_style_all(l);
        lv_obj_set_style_line_width(l, 10, 0);
        lv_obj_set_style_line_rounded(l, true, 0);
        lv_obj_clear_flag(l, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        s_tfx_seg[i] = l;
    }
    lv_timer_create(tfx_poll, 30, NULL);
}

static void touch_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    s_show_touch = !s_show_touch;
    if (!s_show_touch) tfx_hide_all();
    orient_save();
    cfg_update();
}

static void screen_init(void)
{
    touchfx_init();   /* first: it lies beneath the saver, wake and notification layers */
    saver_create();
    s_wake_layer = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_wake_layer);
    lv_obj_set_size(s_wake_layer, LV_PCT(100), LV_PCT(100));
    lv_obj_add_flag(s_wake_layer, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(s_wake_layer, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_add_event_cb(s_wake_layer, wake_layer_cb, LV_EVENT_PRESSED, NULL);
    lv_timer_create(screen_timer_cb, 1000, NULL);
    screen_apply();
}

/* Notifications from HA (issue #19): a banner on the top layer, gone after a tap or
 * NOTIFY_SHOW_MS; dismissing empties the HA helper so the same text can come again. */
#define NOTIFY_SHOW_MS 30000
static lv_obj_t *s_notify, *s_notify_lbl;
static lv_timer_t *s_notify_tmr;

/* LVGL task */
static void notify_dismiss(void)
{
    if (s_notify_tmr) { lv_timer_del(s_notify_tmr); s_notify_tmr = NULL; }
    if (!s_notify || lv_obj_has_flag(s_notify, LV_OBJ_FLAG_HIDDEN)) return;
    lv_obj_add_flag(s_notify, LV_OBJ_FLAG_HIDDEN);
    ha_client_notify_clear();
}

static void notify_tap_cb(lv_event_t *e) { (void)e; notify_dismiss(); }
static void notify_tmr_cb(lv_timer_t *t) { (void)t; s_notify_tmr = NULL; notify_dismiss(); }

static void notify_show(void *arg)
{
    char *text = arg;
    if (!s_notify) {
        s_notify = lv_obj_create(lv_layer_top());
        lv_obj_set_width(s_notify, lv_pct(94));
        lv_obj_set_height(s_notify, LV_SIZE_CONTENT);
        lv_obj_align(s_notify, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_set_style_radius(s_notify, 12, 0);
        lv_obj_set_style_border_width(s_notify, 2, 0);
        lv_obj_set_style_border_color(s_notify, COL_ACCENT(s_light), 0);   /* HA's primary */
        lv_obj_set_style_pad_all(s_notify, 10, 0);
        lv_obj_add_flag(s_notify, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_clear_flag(s_notify, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
        lv_obj_add_event_cb(s_notify, notify_tap_cb, LV_EVENT_CLICKED, NULL);
        s_notify_lbl = lv_label_create(s_notify);
        lv_obj_set_width(s_notify_lbl, lv_pct(100));
        lv_obj_set_style_text_font(s_notify_lbl, &lv_font_emoji_16, 0);
        lv_obj_set_style_text_line_space(s_notify_lbl, 2, 0);
    }
    lv_obj_set_style_bg_color(s_notify, s_light ? lv_color_white() : lv_color_hex(0x2C3440), 0);
    lv_obj_set_style_bg_opa(s_notify, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s_notify_lbl, COL_MAIN(s_light), 0);
    /* measured at its full height first; then at most 3 lines, the rest cut to "..." */
    lv_label_set_long_mode(s_notify_lbl, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(s_notify_lbl, LV_SIZE_CONTENT);
    lv_label_set_text(s_notify_lbl, text);
    free(text);
    lv_obj_update_layout(s_notify_lbl);
    lv_coord_t max_h = 3 * (lv_font_get_line_height(&lv_font_emoji_16) + 2);   /* 3 lines and their spacing */
    if (lv_obj_get_height(s_notify_lbl) > max_h) {
        lv_obj_set_height(s_notify_lbl, max_h);
        lv_label_set_long_mode(s_notify_lbl, LV_LABEL_LONG_DOT);
    }
    screen_wake();                        /* lights the screen first: the 30 s count from here */
    screen_apply();
    lv_obj_clear_flag(s_notify, LV_OBJ_FLAG_HIDDEN);
    lv_obj_move_foreground(s_notify);
    if (s_notify_tmr) lv_timer_reset(s_notify_tmr);
    else {
        s_notify_tmr = lv_timer_create(notify_tmr_cb, NOTIFY_SHOW_MS, NULL);
        lv_timer_set_repeat_count(s_notify_tmr, 1);
    }
}

/* HA task: a new message */
static void ha_notify(const char *text)
{
    size_t n = strlen(text) + 1;
    char *t = malloc(n);
    if (!t) return;
    memcpy(t, text, n);
    if (lvgl_port_lock(0)) {
        lv_async_call(notify_show, t);
        lvgl_port_unlock();
    } else free(t);
}

/* A local change: NVS, HA, backlight */
static void night_changed(void)
{
    ui_save_u8("night", s_night);
    ui_save_u8("nbri", s_night_pct);
    ui_save_u16("scr_to_s", s_timeout_s);
    s_night_pending = true;
    ha_client_set_night(s_night, s_night_pct, s_timeout_s);
    cfg_update();
    screen_apply();
}

static void night_toggle_cb(lv_event_t *e) { (void)e; if (s_swiped) return; s_night = !s_night; night_changed(); }

static void scr_to_cb(lv_event_t *e)
{
    if (s_swiped) return;
    s_timeout_s = SCR_TO[(int)(intptr_t)lv_event_get_user_data(e)];
    night_changed();
    cfg_back();
}

/* HA's values (LVGL task): packed, each field +1 so -1 (no helper) is 0 */
static void night_apply(void *arg)
{
    uint32_t v = (uint32_t)(uintptr_t)arg;
    int night = (int)(v & 0x3) - 1, pct = (int)((v >> 2) & 0xFF) - 1, to = (int)((v >> 10) & 0xFFF) - 1;
    if (s_night_pending) return;
    bool ch = false;
    if (night >= 0 && night != s_night) { s_night = night; ui_save_u8("night", s_night); ch = true; }
    if (pct >= 0 && pct <= 100 && pct != s_night_pct) { s_night_pct = pct; ui_save_u8("nbri", pct); ch = true; }
    if (to >= 0 && to != s_timeout_s) { s_timeout_s = to; ui_save_u16("scr_to_s", to); ch = true; }
    if (ch) { cfg_update(); screen_apply(); }
}

/* Network task: the night helpers' state, -1 for a helper HA doesn't have */
static void ha_night_changed(int night, int pct, int timeout_s)
{
    if (pct > 100) pct = 100;
    if (timeout_s > 3600) timeout_s = 3600;   /* fits the 12 bits below */
    if (!lvgl_port_lock(0)) return;
    if (!s_night_pending)
        lv_async_call(night_apply, (void *)(uintptr_t)((uint32_t)(night + 1) | (uint32_t)(pct + 1) << 2 | (uint32_t)(timeout_s + 1) << 10));
    lvgl_port_unlock();
}

/* ---- Firmware page: version and OTA update (issue #14) ---- */
static lv_obj_t *s_fw_status;
static bool s_fw_busy;
static bool s_fw_avail;            /* the last check found another version (issue #45) */
static bool s_fw_checked;          /* a check ran since boot */
static uint32_t s_fw_check_at;     /* its tick */
#define FW_CHECK_EVERY_MS (10 * 60 * 1000)

static lv_timer_t *s_fw_timer;
static volatile bool s_fw_dirty;

static void fw_labels(void)
{
    static bool was_busy;
    s_fw_dirty = false;
    if (s_fw_status) lv_label_set_text_static(s_fw_status, s_fw_msg);   /* no copy: no heap */
    if (s_fw_busy != was_busy) { was_busy = s_fw_busy; cfg_update(); }   /* the button */
}

/* LVGL timer: shows the OTA task's progress. Polled rather than lv_async_call'ed: during
 * a download the heap must not churn, or the TLS record buffer (16 KB, re-allocated for
 * every record) no longer finds a block */
static void fw_poll(lv_timer_t *t) { if (s_fw_dirty) fw_labels(); }

/* OTA task: progress */
static volatile bool s_fw_install;   /* an install (not a check) is running */
static volatile int s_fw_pct = -1;   /* download / icons progress for HA's update entity */
static void fw_progress(ota_state_t st, int pct, const char *msg)
{
    s_fw_pct = st == OTA_DOWNLOADING ? pct : -1;
    if (st == OTA_FAILED || st == OTA_UP_TO_DATE || st == OTA_AVAILABLE) s_fw_install = false;
    if (!lvgl_port_lock(0)) return;
    snprintf(s_fw_msg, sizeof s_fw_msg, "%s", msg);
    s_fw_busy = st == OTA_CHECKING || st == OTA_DOWNLOADING || st == OTA_REBOOTING;
    if (st == OTA_AVAILABLE || st == OTA_UP_TO_DATE) s_fw_avail = st == OTA_AVAILABLE;
    s_fw_dirty = true;
    lvgl_port_unlock();
    if (st == OTA_FAILED || st == OTA_UP_TO_DATE) ha_client_set_ota_result(msg);   /* reaches HA with the next diagnostics */
}

/* Opening the Firmware screen looks for a new version, at most every FW_CHECK_EVERY_MS */
static void fw_auto_check(void)
{
    if (s_fw_busy || (s_fw_checked && lv_tick_elaps(s_fw_check_at) < FW_CHECK_EVERY_MS)) return;
    if (!ota_check(HA_OTA_URL, fw_progress)) return;
    s_fw_checked = true;
    s_fw_check_at = lv_tick_get();
    s_fw_busy = true;
    snprintf(s_fw_msg, sizeof s_fw_msg, "Checking for updates...");
}

static void fw_update_cb(lv_event_t *e)
{
    if (s_fw_busy) return;
    if (ota_start(HA_OTA_URL, fw_progress)) { s_fw_install = true; s_fw_busy = true; snprintf(s_fw_msg, sizeof s_fw_msg, "Checking..."); }
    fw_labels();
}

/* API task: HA's update entity (esphome_api.c) */
static void esphome_update(esphome_update_t *o)
{
    o->in_progress = s_fw_busy && s_fw_install;
    o->pct = s_fw_pct;
    snprintf(o->current, sizeof o->current, "%s", ota_version());
    snprintf(o->latest, sizeof o->latest, "%s", ota_latest());
    snprintf(o->summary, sizeof o->summary, "%s", s_fw_msg);
    /* HA shows "latest" only after a check: one a minute after boot, then every 6 hours */
    static int64_t next_check_us = 60 * 1000000LL;
    int64_t now = esp_timer_get_time();
    if (!s_fw_busy && now >= next_check_us) {
        next_check_us = now + 6 * 3600 * 1000000LL;
        esphome_update_cmd(false);
    }
}

/* API task: Install starts the same OTA as the Firmware page's Update button; Check looks */
static void esphome_update_cmd(bool install)
{
    if (!lvgl_port_lock(0)) return;
    if (!s_fw_busy && (install ? ota_start(HA_OTA_URL, fw_progress) : ota_check(HA_OTA_URL, fw_progress))) {
        s_fw_busy = true;
        s_fw_install = install;
        if (!install) { s_fw_checked = true; s_fw_check_at = lv_tick_get(); }
        snprintf(s_fw_msg, sizeof s_fw_msg, install ? "Checking..." : "Checking for updates...");
        s_fw_dirty = true;
    }
    lvgl_port_unlock();
}

enum { CFG_UNDECIDED, CFG_VERTICAL, CFG_BACK };
static int s_cfg_mode;                /* what a drag on the open panel does */
static void ha_errors(const char *errors);
static bool s_cfg_open = false;
static bool s_dragging = false;       /* dragging the config panel */
static bool s_paging = false;         /* dragging the sensor pages */
static lv_coord_t s_drag_start_x, s_drag_start_y;

/* ---- Panel building blocks. Every screen is a column of these, full width, so all
 * screens line up the same in both orientations. */
#define CFG_ROW_H    CFG_PX(s_landscape ? 34 : 40)
#define CFG_INNER_W  (CFG_W - 20)
#define CFG_TEXT     (s_light ? lv_color_hex(0x1C1C1E) : lv_color_white())
#define CFG_ACCENT   theme_col(s_light, THEME_PRIMARY, s_light ? 0x0B7FAB : 0x18BCF2)
#define CFG_LINE     lv_color_hex(s_light ? 0xDDE1E6 : 0x2A2F36)
#define CFG_FILL     lv_color_hex(s_light ? 0xE3E7EC : 0x2A2F36)
#define CFG_SEL      lv_color_hex(s_light ? 0xFFFFFF : 0x4A5058)

/* A plain container in the body: no theme styles, not scrollable, presses go to its parent */
static lv_obj_t *cfg_box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE);
    return o;
}

/* Something to tap: pressed feedback, cb gets ud as user data */
static void cfg_tappable(lv_obj_t *o, lv_event_cb_t cb, void *ud)
{
    lv_obj_add_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_bg_color(o, CFG_ACCENT, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(o, LV_OPA_30, LV_STATE_PRESSED);
    lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, ud);
}

/* A full-width row with a label on the left; tappable when cb is set */
static lv_obj_t *cfg_row(const char *label, lv_event_cb_t cb, void *ud, bool enabled)
{
    lv_obj_t *r = cfg_box(s_cfg_body);
    lv_obj_set_size(r, CFG_W, CFG_ROW_H);
    lv_obj_set_style_border_side(r, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(r, 1, 0);
    lv_obj_set_style_border_color(r, CFG_LINE, 0);
    lv_obj_set_style_pad_hor(r, CFG_PX(10) + BSP_SAFE_INSET, 0);
    if (cb && enabled) cfg_tappable(r, cb, ud);
    lv_obj_t *l = lv_label_create(r);
    lv_label_set_text(l, label);
    lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
    lv_obj_set_style_max_width(l, CFG_W - 2 * (CFG_PX(10) + BSP_SAFE_INSET), 0);   /* cfg_value() narrows it */
    lv_obj_set_style_text_font(l, &CFG_F16, 0);
    lv_obj_set_style_text_color(l, enabled ? CFG_TEXT : COL_SEC(s_light), 0);
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);
    return r;
}

/* The row's value on the right, with a chevron when the row opens another screen */
static void cfg_value(lv_obj_t *row, const char *text, bool chevron)
{
    lv_obj_t *v = lv_label_create(row);
    lv_label_set_text(v, text);
    lv_label_set_long_mode(v, LV_LABEL_LONG_DOT);
    /* whatever the label leaves */
    lv_point_t ls;
    lv_obj_t *l = lv_obj_get_child(row, 0);
    lv_txt_get_size(&ls, lv_label_get_text(l), &CFG_F16, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_coord_t lw = LV_MIN(ls.x, CFG_W - 2 * (CFG_PX(10) + BSP_SAFE_INSET) - CFG_PX(40));     /* the value keeps at least 40 px (scaled) */
    lv_obj_set_style_max_width(l, lw, 0);
    lv_obj_set_style_max_width(v, CFG_W - 2 * (CFG_PX(10) + BSP_SAFE_INSET) - lw - (chevron ? CFG_PX(16) : 0) - 6, 0);
    lv_obj_set_style_text_font(v, &CFG_F14, 0);
    lv_obj_set_style_text_color(v, COL_SEC(s_light), 0);
    lv_obj_align(v, LV_ALIGN_RIGHT_MID, chevron ? -CFG_PX(16) : 0, 0);
    if (!chevron) return;
    lv_obj_t *c = lv_label_create(row);
    lv_label_set_text(c, LV_SYMBOL_RIGHT);
    lv_obj_set_style_text_font(c, &CFG_F14, 0);
    lv_obj_set_style_text_color(c, COL_SEC(s_light), 0);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, 0, 0);
}

/* A row that opens screen scr */
static void cfg_nav_cb(lv_event_t *e);
static void cfg_nav(const char *label, const char *value, int scr, bool enabled)
{
    cfg_value(cfg_row(label, cfg_nav_cb, (void *)(intptr_t)scr, enabled), value, true);
}

/* A row with an on/off switch; the whole row toggles */
static void cfg_toggle(const char *label, bool on, lv_event_cb_t cb)
{
    lv_obj_t *r = cfg_row(label, cb, NULL, true);
    lv_obj_t *sw = lv_switch_create(r);
    lv_obj_clear_flag(sw, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(sw, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(sw, CFG_PX(40), CFG_PX(22));
    lv_obj_set_style_bg_color(sw, CFG_FILL, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sw, CFG_ACCENT, LV_PART_INDICATOR | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(sw, lv_color_white(), LV_PART_KNOB);
    if (on) lv_obj_add_state(sw, LV_STATE_CHECKED);
    lv_obj_align(sw, LV_ALIGN_RIGHT_MID, 0, 0);
}

/* One choice of a list; the chosen one is ticked */
static void cfg_option(const char *label, bool chosen, lv_event_cb_t cb, int i)
{
    lv_obj_t *r = cfg_row(label, cb, (void *)(intptr_t)i, true);
    if (!chosen) return;
    lv_obj_set_style_text_color(lv_obj_get_child(r, 0), CFG_ACCENT, 0);
    lv_obj_t *c = lv_label_create(r);
    lv_label_set_text(c, LV_SYMBOL_OK);
    lv_obj_set_style_text_font(c, &CFG_F16, 0);
    lv_obj_set_style_text_color(c, CFG_ACCENT, 0);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, 0, 0);
}

/* A small grey heading above a group */
static void cfg_caption(const char *text)
{
    lv_obj_t *l = lv_label_create(s_cfg_body);
    lv_label_set_text(l, text);
    lv_obj_set_width(l, CFG_W);
    lv_obj_set_style_pad_hor(l, CFG_PX(10) + BSP_SAFE_INSET, 0);   /* as the rows' text */
    lv_obj_set_style_pad_top(l, CFG_PX(8), 0);
    lv_obj_set_style_pad_bottom(l, CFG_PX(4), 0);
    lv_obj_set_style_text_font(l, &CFG_F14, 0);
    lv_obj_set_style_text_color(l, COL_SEC(s_light), 0);
}

/* A filled, rounded button-like box of the inner width */
static lv_obj_t *cfg_fill_box(lv_obj_t *parent, lv_coord_t w, lv_coord_t h, bool sel)
{
    lv_obj_t *o = cfg_box(parent);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, 8, 0);
    lv_obj_set_style_bg_color(o, sel ? CFG_SEL : CFG_FILL, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    return o;
}

static lv_obj_t *cfg_center_label(lv_obj_t *parent, const char *text, const lv_font_t *font)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_label_set_text(l, text);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, CFG_TEXT, 0);
    lv_obj_center(l);
    return l;
}

/* Two choices side by side, the current one (sel, -1 for none) raised; cb gets 0 or 1 */
static void cfg_segmented(const char *a, const char *b, int sel, lv_event_cb_t cb)
{
    /* a bit wider than the other blocks, so "Landscape" fits a half in portrait */
    lv_obj_t *s = cfg_fill_box(s_cfg_body, CFG_W - 12, CFG_ROW_H, false);
    lv_obj_set_style_pad_all(s, 2, 0);
    lv_obj_set_style_pad_column(s, 2, 0);
    lv_obj_set_flex_flow(s, LV_FLEX_FLOW_ROW);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *o = cfg_fill_box(s, 10, lv_pct(100), i == sel);
        lv_obj_set_flex_grow(o, 1);
        lv_obj_set_style_radius(o, 6, 0);
        cfg_tappable(o, cb, (void *)(intptr_t)i);
        cfg_center_label(o, i ? b : a, &CFG_F14);
    }
}

/* − value + with a level bar below; cb gets -1 or +1 */
static void cfg_stepper(int pct, lv_event_cb_t cb)
{
    lv_obj_t *w = cfg_box(s_cfg_body);
    lv_obj_set_size(w, CFG_INNER_W, LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(w, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(w, 6, 0);
    lv_obj_t *s = cfg_box(w);
    lv_obj_set_size(s, CFG_INNER_W, CFG_ROW_H);
    lv_obj_set_flex_flow(s, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(s, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (int i = 0; i < 2; i++) {
        lv_obj_t *b = cfg_fill_box(s, CFG_ROW_H, CFG_ROW_H, false);
        cfg_tappable(b, cb, (void *)(intptr_t)(i ? 1 : -1));
        cfg_center_label(b, i ? LV_SYMBOL_PLUS : LV_SYMBOL_MINUS, &CFG_F16);
        if (i) break;
        lv_obj_t *v = lv_label_create(s);
        lv_label_set_text_fmt(v, "%d %%", pct);
        lv_obj_set_style_text_font(v, &CFG_F22, 0);
        lv_obj_set_style_text_color(v, CFG_TEXT, 0);
    }
    lv_obj_t *bar = lv_bar_create(w);
    lv_obj_remove_style_all(bar);
    lv_obj_set_size(bar, CFG_INNER_W, 4);
    lv_bar_set_range(bar, 0, 100);
    lv_bar_set_value(bar, pct, LV_ANIM_OFF);
    lv_obj_set_style_radius(bar, 2, LV_PART_MAIN);
    lv_obj_set_style_radius(bar, 2, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(bar, CFG_FILL, LV_PART_MAIN);
    lv_obj_set_style_bg_color(bar, CFG_ACCENT, LV_PART_INDICATOR);
    lv_obj_clear_flag(bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(bar, LV_OBJ_FLAG_EVENT_BUBBLE);
}

/* A full-width action button */
static void cfg_button(const char *text, lv_event_cb_t cb, bool enabled)
{
    lv_obj_t *s = cfg_box(s_cfg_body);   /* the gap above it */
    lv_obj_set_size(s, CFG_W, 8);
    lv_obj_t *b = cfg_fill_box(s_cfg_body, CFG_INNER_W, CFG_ROW_H, false);
    if (enabled) cfg_tappable(b, cb, NULL);
    lv_obj_t *l = cfg_center_label(b, text, &CFG_F16);
    if (!enabled) lv_obj_set_style_text_color(l, COL_SEC(s_light), 0);
}

/* ---- The screens. What one shows depends only on cfg_sig_t: cfg_update() rebuilds the
 * screen when that changes, so no callback has to know which labels to touch. */
typedef struct {
    int scr, cur_view, cur_dash, nviews, ndash;
    uint32_t lists;                        /* hash of the view and dashboard titles */
    uint16_t pres_secs;
    uint8_t bri, night_pct;
    uint16_t timeout;
    bool fw_avail, light, landscape, auto_rot, motion, saver, theme_known, busy, view_pending, refreshing, offline, pres_on, night, fw_busy, setup_armed, fps;
    char board[32];
} cfg_sig_t;
static cfg_sig_t s_cfg_sig;
static bool s_setup_armed;           /* Network: the setup button was tapped once */
static bool s_cfg_built, s_cfg_queued;

static uint32_t cfg_hash(uint32_t h, const layout_view_t *items, int n)
{
    for (int i = 0; i < n; i++)
        for (const char *c = items[i].title; *c; c++) h = (h ^ (uint8_t)*c) * 16777619u;
    return h;
}

static void cfg_sig(cfg_sig_t *s)
{
    memset(s, 0, sizeof(*s));              /* padding too: compared with memcmp */
    s->scr = s_cfg_scr;
    s->cur_view = s_cur_view; s->cur_dash = s_cur_dash; s->nviews = s_nviews; s->ndash = s_ndash;
    s->lists = cfg_hash(cfg_hash(2166136261u, s_views, s_nviews), s_dashes, s_ndash);
    s->pres_secs = s_pres_secs;
    s->bri = s_boot_bri; s->night_pct = s_night_pct; s->timeout = s_timeout_s;
    s->light = s_light; s->landscape = s_landscape; s->auto_rot = s_auto_rot; s->motion = s_motion_wake; s->saver = s_saver; s->fps = s_show_fps; s->theme_known = s_theme_known;
    s->busy = s_busy; s->view_pending = s_view_pending; s->refreshing = s_refreshing;
    s->offline = s_offline_state; s->pres_on = s_pres_on; s->night = s_night; s->fw_busy = s_fw_busy; s->fw_avail = s_fw_avail;
    s->setup_armed = s_setup_armed;
    snprintf(s->board, sizeof(s->board), "%s", s_board_name);
}

static void secs_text(char *b, size_t n, unsigned secs)
{
    if (secs >= 60) snprintf(b, n, "%u min", secs / 60);
    else snprintf(b, n, "%u s", secs);
}

static void timeout_text(char *b, size_t n, unsigned secs)
{
    if (!secs) snprintf(b, n, "Never");
    else if (secs % 60) snprintf(b, n, "After %u s", secs);
    else snprintf(b, n, "After %u min", secs / 60);
}

static void bri_step_cb(lv_event_t *e);
static void theme_seg_cb(lv_event_t *e);
static void orient_seg_cb(lv_event_t *e);
static void night_step_cb(lv_event_t *e);
static void scr_to_cb(lv_event_t *e);
static void dash_pick_cb(lv_event_t *e);
static void view_pick_cb(lv_event_t *e);

static void cfg_build_home(void)
{
    char b[24];
    lv_obj_t *r = cfg_row(s_refreshing ? LV_SYMBOL_REFRESH " Refreshing..." :
                          s_offline_state ? LV_SYMBOL_REFRESH " Connecting..." : LV_SYMBOL_REFRESH " Refresh",
                          refresh_cb, NULL, !s_busy);
    (void)r;
    const char *dash = s_cur_dash >= 0 ? s_dashes[s_cur_dash].title : s_ndash ? "Choose" : "-";
    cfg_nav("Dashboard", dash, CS_DASH, !s_busy && s_ndash > 0);
    const char *view = s_view_pending ? "Loading..." : s_cur_view >= 0 ? s_views[s_cur_view].title : "-";
    cfg_nav("View", view, CS_VIEW, !s_busy && s_nviews > 0);
    snprintf(b, sizeof(b), "%u %%", s_boot_bri);
    cfg_nav("Display", b, CS_DISPLAY, true);
    if (s_pres_on) secs_text(b, sizeof(b), s_pres_secs);
    cfg_nav("Presentation", s_pres_on ? b : "Off", CS_PRES, true);
    cfg_nav("Night", s_night ? "On" : "Off", CS_NIGHT, true);
    cfg_nav("Network", prov_ssid()[0] ? prov_ssid() : "-", CS_NET, true);
    cfg_nav("Firmware", s_fw_avail ? "Update available" : ota_version(), CS_FW, true);
}

/* Network: the second tap asks for the setup portal and restarts into it */
static void setup_mode_cb(lv_event_t *e)
{
    (void)e;
    if (!s_setup_armed) { s_setup_armed = true; cfg_update(); return; }
    ESP_LOGI(TAG, "setup mode asked for from the config panel, restarting");
    prov_request_portal("");
    esp_restart();
}

/* The HA URL without its scheme */
static const char *ha_host_text(void)
{
    const char *u = prov_url(), *h = strstr(u, "://");
    return h ? h + 3 : u[0] ? u : "-";
}

static void cfg_build_screen(void)
{
    char b[24];
    switch (s_cfg_scr) {
    case CS_HOME:
        cfg_build_home();
        break;
    case CS_DISPLAY:
        cfg_caption("Brightness");
        cfg_stepper(s_boot_bri, bri_step_cb);
        cfg_caption("Theme");
        cfg_segmented("Dark", "Light", s_theme_known ? s_light : -1, theme_seg_cb);
        cfg_caption("Orientation");
        cfg_segmented("Portrait", "Landscape", s_auto_rot ? -1 : s_landscape, orient_seg_cb);
#if BSP_HAS_IMU
        cfg_toggle("Auto-rotate", s_auto_rot, auto_rot_cb);
        cfg_toggle("Wake on pick-up", s_motion_wake, motion_cb);
#endif
        cfg_toggle("Show FPS", s_show_fps, fps_cb);
        cfg_toggle("Show touches", s_show_touch, touch_cb);
        break;
    case CS_PRES:
        cfg_toggle("On", s_pres_on, pres_toggle_cb);
        cfg_caption("Next page after");
        for (int i = 0; i < (int)(sizeof(PRES_SECS) / sizeof(PRES_SECS[0])); i++) {
            secs_text(b, sizeof(b), PRES_SECS[i]);
            cfg_option(b, PRES_SECS[i] == s_pres_secs, pres_interval_cb, i);
        }
        break;
    case CS_NIGHT:
        cfg_toggle("Night mode", s_night, night_toggle_cb);
        cfg_caption("Night brightness");
        cfg_stepper(s_night_pct, night_step_cb);
        cfg_caption("Screen");
        timeout_text(b, sizeof(b), s_timeout_s);
        cfg_nav("Turn off", b, CS_SCRTO, true);
        cfg_toggle("Clock instead", s_saver, saver_cb);
        break;
    case CS_SCRTO:
        for (int i = 0; i < (int)(sizeof(SCR_TO) / sizeof(SCR_TO[0])); i++) {
            timeout_text(b, sizeof(b), SCR_TO[i]);
            cfg_option(b, SCR_TO[i] == s_timeout_s, scr_to_cb, i);
        }
        break;
    case CS_FW:
        cfg_value(cfg_row("Version", NULL, NULL, true), ota_version(), false);
        cfg_value(cfg_row("Latest", NULL, NULL, true), ota_latest()[0] ? ota_latest() : "-", false);
        cfg_value(cfg_row("Name", NULL, NULL, true), s_board_name[0] ? s_board_name : "-", false);
        cfg_value(cfg_row("ID", NULL, NULL, true), ha_client_board_id()[0] ? ha_client_board_id() : "-", false);
        cfg_button(s_fw_busy ? "Checking..." : s_fw_avail ? LV_SYMBOL_DOWNLOAD " Update" : LV_SYMBOL_REFRESH " Check again",
                   fw_update_cb, !s_fw_busy);
        s_fw_status = lv_label_create(s_cfg_body);
        lv_obj_set_width(s_fw_status, CFG_INNER_W);
        lv_obj_set_style_pad_top(s_fw_status, 8, 0);
        lv_label_set_long_mode(s_fw_status, LV_LABEL_LONG_WRAP);
        lv_obj_set_style_text_align(s_fw_status, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(s_fw_status, &CFG_F14, 0);
        lv_obj_set_style_text_color(s_fw_status, COL_SEC(s_light), 0);
        lv_label_set_text_static(s_fw_status, s_fw_msg);
        if (!s_fw_timer) s_fw_timer = lv_timer_create(fw_poll, 250, NULL);
        break;
    case CS_NET:
        cfg_value(cfg_row("Wi-Fi", NULL, NULL, true), prov_ssid()[0] ? prov_ssid() : "-", false);
        cfg_value(cfg_row("HA host", NULL, NULL, true), ha_host_text(), false);
        cfg_button(s_setup_armed ? "Tap again to restart" : LV_SYMBOL_SETTINGS " Setup mode", setup_mode_cb, true);
        cfg_caption("Restarts into the setup portal to change Wi-Fi or Home Assistant.");
        break;
    case CS_DASH:
        for (int i = 0; i < s_ndash; i++) cfg_option(s_dashes[i].title, i == s_cur_dash, dash_pick_cb, i);
        break;
    case CS_VIEW:
        for (int i = 0; i < s_nviews; i++) cfg_option(s_views[i].title, i == s_cur_view, view_pick_cb, i);
        break;
    }
}

/* (Re)build the current screen; keeps the scroll position when it's the same screen */
static void cfg_build(void)
{
    if (!s_cfg_body) return;
    bool same = s_cfg_built && s_cfg_sig.scr == s_cfg_scr;
    lv_coord_t sy = same ? lv_obj_get_scroll_y(s_cfg_body) : 0;
    lv_obj_clean(s_cfg_body);
    s_fw_status = NULL;
    lv_obj_scroll_to_y(s_cfg_body, 0, LV_ANIM_OFF);
    lv_obj_add_flag(s_cfg_body, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(s_cfg_body, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_flex_flow(s_cfg_body, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(s_cfg_body, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_START);

    if (s_cfg_scr == CS_HOME) {
        lv_label_set_text_fmt(s_cfg_title, LV_SYMBOL_CLOSE " %s", s_cfg_titles[CS_HOME]);
    } else {
        lv_label_set_text_fmt(s_cfg_title, LV_SYMBOL_LEFT " %s", s_cfg_titles[s_cfg_scr]);
    }
    lv_obj_set_style_text_color(s_cfg_title, CFG_TEXT, 0);
    /* The status icons show on the list; detail screens give their room to the title.
     * A title still too long gets a smaller font. */
    bool home = s_cfg_scr == CS_HOME;
    lv_obj_t *icons[] = {s_wifi_icon[1], s_ha_icon[1], s_bat_pct >= 0 ? s_bat_icon[1] : NULL};
    for (int i = 0; i < 3; i++)
        if (icons[i]) { if (home) lv_obj_clear_flag(icons[i], LV_OBJ_FLAG_HIDDEN); else lv_obj_add_flag(icons[i], LV_OBJ_FLAG_HIDDEN); }
    const lv_coord_t room = CFG_W - 20 - (home ? (s_bat_pct >= 0 ? 100 : 44) : 0);
    lv_point_t ts;
    lv_txt_get_size(&ts, lv_label_get_text(s_cfg_title), &CFG_F20, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const lv_font_t *tf = ts.x > room ? &CFG_F16 : &CFG_F20;
    lv_obj_set_style_text_font(s_cfg_title, tf, 0);

    cfg_build_screen();

    /* a screen that fits doesn't scroll: a drag on it moves the panel (up closes it, right
     * goes back). One that scrolls keeps its drags; the header still moves the panel. */
    lv_obj_update_layout(s_cfg_body);
    if (lv_obj_get_scroll_bottom(s_cfg_body) <= 0) {
        lv_obj_clear_flag(s_cfg_body, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(s_cfg_body, LV_OBJ_FLAG_EVENT_BUBBLE);
    } else if (sy) {
        lv_obj_scroll_to_y(s_cfg_body, sy, LV_ANIM_OFF);
    }
    cfg_sig(&s_cfg_sig);
    s_cfg_built = true;
}

/* Rebuild when anything the screen shows has changed. Deferred: callers may be running
 * inside an event of an object the rebuild deletes. Must be called with the LVGL lock held. */
static void cfg_update_async(void *arg)
{
    (void)arg;
    s_cfg_queued = false;
    cfg_sig_t now;
    cfg_sig(&now);
    if (!s_cfg_built || memcmp(&now, &s_cfg_sig, sizeof(now))) cfg_build();
}

static void cfg_update(void)
{
    if (!s_cfg_body || s_cfg_queued) return;
    s_cfg_queued = true;
    lv_async_call(cfg_update_async, NULL);
}

static void cfg_show(int scr)
{
    s_cfg_scr = scr;
    s_setup_armed = false;
    cfg_update();
}

static void cfg_back(void) { cfg_show(s_cfg_parent[s_cfg_scr]); }

static void fw_auto_check(void);
static void cfg_nav_cb(lv_event_t *e)
{
    if (s_swiped) return;
    int scr = (int)(intptr_t)lv_event_get_user_data(e);
    if (scr == CS_FW) fw_auto_check();
    cfg_show(scr);
}
static void cfg_slide_to(bool open);
/* The header: back on a detail screen, closes the panel on the list */
static void cfg_back_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    if (s_cfg_scr != CS_HOME) cfg_back();
    else cfg_slide_to(false);
}

/* A press on the body: a new touch, not (yet) a swipe. Rows report to the body even while
 * it scrolls and keeps its presses from the panel's swipe handler. */
static void cfg_body_press_cb(lv_event_t *e) { (void)e; s_swiped = false; pres_touch(); }

/* Brightness steps of 10 %, at least 5 % (so the screen never goes dark) */
static void bri_step_cb(lv_event_t *e)
{
    if (s_swiped) return;
    int d = (int)(intptr_t)lv_event_get_user_data(e), v = s_boot_bri;
    v = d > 0 ? LV_MIN(100, (v / 10 + 1) * 10) : LV_MAX(5, (v - 1) / 10 * 10);
    s_boot_bri = (uint8_t)v;
    ui_save_u8("bri", s_boot_bri);   /* % of the range, for boot */
    s_bri_pending = true;
    ha_client_set_brightness(s_bri_min + v * (s_bri_max - s_bri_min) / 100.0f);
    screen_apply();   /* at night the night level stays */
    cfg_update();
}

static void night_step_cb(lv_event_t *e)
{
    if (s_swiped) return;
    int d = (int)(intptr_t)lv_event_get_user_data(e), v = s_night_pct;
    v = d > 0 ? LV_MIN(100, (v / 10 + 1) * 10) : LV_MAX(0, (v - 1) / 10 * 10);
    s_night_pct = (uint8_t)v;
    night_changed();
}

static void theme_seg_cb(lv_event_t *e)
{
    bool light = lv_event_get_user_data(e) != NULL;
    if (s_swiped || (s_theme_known && light == s_light)) return;
    theme_set(light);
}

static void orient_seg_cb(lv_event_t *e)
{
    if (s_swiped || (!s_auto_rot && (lv_event_get_user_data(e) != NULL) == s_landscape)) return;
    if (s_auto_rot) {   /* a fixed orientation ends auto-rotate */
        s_auto_rot = false;
        orient_save();
        s_autorot_pending = true;
        ha_client_set_auto_rotate(false);
        if ((lv_event_get_user_data(e) != NULL) == s_landscape) { cfg_update(); return; }
    }
    orient_cb(e);
}

static void cfg_anim_y(void *obj, int32_t y) { lv_obj_set_y(obj, y); }

/* Closed, it starts on the list again next time */
static void cfg_slide_to(bool open)
{
    s_cfg_open = open;
    if (!open && s_cfg_scr != CS_HOME) cfg_show(CS_HOME);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_cfg);
    lv_anim_set_exec_cb(&a, cfg_anim_y);
    lv_anim_set_values(&a, lv_obj_get_y(s_cfg), open ? 0 : -CFG_H);
    lv_anim_set_time(&a, 180);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

/* Serial 'C<n>': open the panel on screen n (0 list, 1 display, 2 presentation, 3 night,
 * 4 firmware, 5 dashboards, 6 views, 7 screen off); n >= CS_COUNT closes it */
static void cfg_test_open(int page)
{
    if (page >= CS_COUNT) { cfg_slide_to(false); return; }
    s_cfg_scr = page;
    cfg_build();
    cfg_slide_to(true);
}

/* Registered on the main screen (to open) and on the panel (to close / go back) */
static void edge_swipe_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_get_act(), &p);

    if (code == LV_EVENT_PRESSED) {
        dots_show();
        pres_touch();
        s_dragging = s_cfg_open || p.y <= CFG_EDGE;
        s_paging = !s_dragging && s_strip && !s_view_pending;   /* switching: stay on this page */
        s_drag_start_x = p.x;
        s_drag_start_y = p.y;
        s_cfg_mode = s_cfg_open ? CFG_UNDECIDED : CFG_VERTICAL;
        s_swiped = false;
        if (s_dragging) lv_anim_del(s_cfg, cfg_anim_y);
        if (s_paging) lv_anim_del(s_strip, strip_anim_x);
    } else if (code == LV_EVENT_PRESSING && s_paging) {
        /* pages follow the finger; past the first/last page they resist (move at 1/4
         * speed, at most 30 px) and spring back on release, to show it's the end */
        lv_coord_t dx = p.x - s_drag_start_x;
        bool at_end = (dx > 0 && s_page == 0) || (dx < 0 && s_page == PAGE_COUNT - 1);
        if (at_end) {
            dx /= 4;
            if (dx > 30) dx = 30;
            if (dx < -30) dx = -30;
        } else {
            if (dx > PAGE_W) dx = PAGE_W;
            if (dx < -PAGE_W) dx = -PAGE_W;
        }
        lv_obj_set_x(s_strip, -s_page * PAGE_W + dx);
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && s_paging) {
        s_paging = false;
        lv_coord_t dx = p.x - s_drag_start_x;
        lv_coord_t dy = p.y - s_drag_start_y;
        if (code == LV_EVENT_RELEASED && LV_ABS(dx) < 8 && LV_ABS(dy) < 8) { value_tap(p); return; }
        show_page(dx <= -SWIPE_MIN ? s_page + 1 : dx >= SWIPE_MIN ? s_page - 1 : s_page);
    } else if (code == LV_EVENT_PRESSING && s_dragging) {
        lv_coord_t dx = p.x - s_drag_start_x;
        lv_coord_t dy = p.y - s_drag_start_y;
        if (s_cfg_mode == CFG_UNDECIDED) { /* decide by the first 8 px of movement */
            if (LV_ABS(dx) < 8 && LV_ABS(dy) < 8) return;
            s_swiped = true;
            s_cfg_mode = LV_ABS(dx) > LV_ABS(dy) ? CFG_BACK : CFG_VERTICAL;
        }
        if (s_cfg_mode != CFG_VERTICAL) return;
        lv_coord_t y = (s_cfg_open ? 0 : -CFG_H) + dy;
        if (y > 0) y = 0;
        if (y < -CFG_H) y = -CFG_H;
        lv_obj_set_y(s_cfg, y);
    } else if ((code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) && s_dragging) {
        s_dragging = false;
        if (s_cfg_mode == CFG_BACK) {   /* a swipe to the right: one screen back */
            if (p.x - s_drag_start_x >= SWIPE_MIN && s_cfg_scr != CS_HOME) cfg_back();
        } else if (s_cfg_mode == CFG_VERTICAL) {
#if LAYOUT_GRID   /* a short swipe is enough: 24 px down opens, 24 px up closes */
            lv_coord_t dy = p.y - s_drag_start_y;
            cfg_slide_to(s_cfg_open ? dy > -24 : dy >= 24);
#else
            cfg_slide_to(lv_obj_get_y(s_cfg) > -CFG_H / 2);
#endif
        }
    }
}


/* Forecast, calendar and todo items as HA sent them. They outlive create_ui (a rotation or
 * theme change redraws them; HA only sends them again when they change) and go with the
 * layout, whose rows they belong to. */
static void free_card_data(void)
{
    for (int p = 0; p < LAYOUT_MAX_PAGES; p++)
        for (int r = 0; r < LAYOUT_MAX_ROWS; r++) {
            free(s_fc_data[p][r]); s_fc_data[p][r] = NULL;
            free(s_cal_data[p][r]); s_cal_data[p][r] = NULL;
            free(s_todo_data[p][r]); s_todo_data[p][r] = NULL;
        }
}

static void create_ui(void)
{
    lv_obj_t *scr = lv_scr_act();
    lv_anim_del_all();
    lv_obj_clean(scr);
    s_page_title = s_title_icon = s_status_bg = NULL;
    s_dots_box = NULL;                    /* deleted with the screen: don't touch them */
    s_wifi_icon[0] = s_ha_icon[0] = s_wifi_icon[1] = s_ha_icon[1] = NULL;
    s_bat_icon[0] = s_bat_icon[1] = NULL;
    pic_free_all();
    /* back on the page shown before the reboot, once there are pages */
    if (s_boot_page >= 0 && PAGE_COUNT) { s_page = s_boot_page; s_boot_page = -1; }
    /* stay on the current page across rebuilds (rotation, new layout) when it still exists */
    if (s_page >= PAGE_COUNT) s_page = 0;
    s_sel = -1;
    memset(s_zoom, 0, sizeof(s_zoom));
    memset(s_crisp, 0, sizeof(s_crisp));
    s_cfg_open = false;               /* the panel screen is kept across rebuilds */
    s_dragging = s_paging = false;
    memset(s_val, 0, sizeof(s_val));
    memset(s_icon, 0, sizeof(s_icon));
    memset(s_gz_val, 0, sizeof(s_gz_val));
    memset(s_gl_name, 0, sizeof(s_gl_name));
    memset(s_gl_state, 0, sizeof(s_gl_state));
    for (int p = 0; p < LAYOUT_MAX_PAGES; p++)    /* objects are gone; pending taps are dropped */
        for (int r = 0; r < LAYOUT_MAX_ROWS; r++) {
            if (s_th[p][r].timer) lv_timer_del(s_th[p][r].timer);
            memset(&s_th[p][r], 0, sizeof(th_t));
            memset(&s_med[p][r], 0, sizeof(med_t));
            if (s_lt[p][r].timer) lv_timer_del(s_lt[p][r].timer);
            memset(&s_lt[p][r], 0, sizeof(lt_t));
        }
    icons_free();
    memset(s_unit, 0, sizeof(s_unit));
    memset(s_name, 0, sizeof(s_name));
    memset(s_g_val_, 0, sizeof(s_g_val_));
    memset(s_g_unit_, 0, sizeof(s_g_unit_));
    memset(s_g_name_, 0, sizeof(s_g_name_));
    memset(s_chart_, 0, sizeof(s_chart_));
    memset(s_btn, 0, sizeof(s_btn));
    memset(s_btn_name, 0, sizeof(s_btn_name));
    memset(s_btn_state, 0, sizeof(s_btn_state));
    memset(s_btn_pending, 0, sizeof(s_btn_pending));
    memset(s_btn_st, 0, sizeof(s_btn_st));   /* "--" until the first poll */
    memset(s_clk_time, 0, sizeof(s_clk_time));
    memset(s_clk_small, 0, sizeof(s_clk_small));
    memset(s_clk_bg, 0, sizeof(s_clk_bg));
    memset(s_wx_temp, 0, sizeof(s_wx_temp));
    memset(s_fc_box, 0, sizeof(s_fc_box));
    memset(s_cal_box, 0, sizeof(s_cal_box));
    memset(s_todo_box, 0, sizeof(s_todo_box));
    memset(s_full, 0, sizeof(s_full));
    s_fw_status = NULL;
    s_cfg_body = NULL;
    set_screen_bg(scr, s_light);
    lv_obj_clear_flag(scr, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(scr, edge_swipe_cb, LV_EVENT_ALL, NULL);

    /* Main screen: sensor pages and status line */
    create_pages(scr);
    if (s_strip) lv_obj_set_x(s_strip, -s_page * PAGE_W);
    pic_report();
    create_status_icons(scr, 0);

    /* Config panel, parked just above the top edge */
    s_cfg = lv_obj_create(scr);
    lv_obj_set_size(s_cfg, CFG_W, SCR_H);
    lv_obj_set_pos(s_cfg, 0, -CFG_H);
    lv_obj_set_style_radius(s_cfg, 0, 0);
    lv_obj_set_style_border_width(s_cfg, 0, 0);
    lv_obj_set_style_pad_all(s_cfg, 0, 0);
    lv_obj_clear_flag(s_cfg, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(s_cfg, edge_swipe_cb, LV_EVENT_ALL, NULL);

    /* Header: the title after a close (list) or back (detail screens) arrow; tap it */
    s_cfg_back = cfg_box(s_cfg);
    lv_obj_set_size(s_cfg_back, LV_SIZE_CONTENT, CFG_HDR_H);
    lv_obj_set_style_pad_hor(s_cfg_back, CFG_PX(10) + BSP_CORNER_PAD, 0);
    lv_obj_add_flag(s_cfg_back, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_cfg_back, cfg_back_cb, LV_EVENT_CLICKED, NULL);
    s_cfg_title = lv_label_create(s_cfg_back);
    lv_obj_set_style_text_font(s_cfg_title, &CFG_F20, 0);
    lv_obj_align(s_cfg_title, LV_ALIGN_LEFT_MID, 0, 0);

    /* Body: the current screen's rows, below the header */
    s_cfg_body = lv_obj_create(s_cfg);
    lv_obj_remove_style_all(s_cfg_body);
    lv_obj_set_size(s_cfg_body, CFG_W, SCR_H - CFG_HDR_H);
    lv_obj_set_pos(s_cfg_body, 0, CFG_HDR_H);
    lv_obj_set_style_pad_bottom(s_cfg_body, 6, 0);
    lv_obj_set_scroll_dir(s_cfg_body, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_cfg_body, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_add_event_cb(s_cfg_body, cfg_body_press_cb, LV_EVENT_PRESSED, NULL);
    s_cfg_built = false;
    if (!s_pres_timer) { s_pres_timer = lv_timer_create(pres_timer_cb, 1000, NULL); pres_touch(); }

    /* Status icons on the panel too, since the panel covers the main screen's */
    create_status_icons(s_cfg, 1);
#if BSP_HAS_BATTERY
    battery_update();
#endif
    show_status(HA_STATE_OFFLINE);
    apply_panel_theme(s_light);
    cfg_build();
}

/* Panel colours for the current theme; the screen follows via cfg_update().
 * Must be called with the LVGL lock held. */
static void apply_panel_theme(bool light)
{
    if (!s_cfg) return;
    lv_obj_set_style_bg_color(s_cfg, lv_color_hex(light ? 0xF4F6F9 : 0x15181D), 0);
    lv_obj_set_style_text_color(s_cfg_title, light ? lv_color_hex(0x1C1C1E) : lv_color_white(), 0);
    cfg_update();
}

/* While a refresh or a view change is on its way, refresh, dashboard and view take no
 * input (greyed out). The rest stays usable: it applies at once and is sent to Home
 * Assistant in the background. Must be called with the LVGL lock held. */
static void set_busy(bool busy)
{
    s_busy = busy;
    cfg_update();
}

/* Wi-Fi icon: green = connected, grey = not. HA dot: grey = not connected yet, green = HA answered, red = HA error; it pulses while connecting or reading.
 * Must be called with the LVGL lock held. */

/* HA dot fades in and out while connecting (no Wi-Fi) or while data is being read */
static bool s_net_busy, s_offline = true, s_ha_ok;
static void dot_opa_cb(void *obj, int32_t v) { lv_obj_set_style_bg_opa(obj, (lv_opa_t)v, 0); }
/* Busy flips on and off with every request (many at start-up): the pulse and the fade-out
 * wait until it has been quiet for STATUS_SETTLE_MS, so the dot doesn't blink */
#define STATUS_SETTLE_MS 1500
static lv_timer_t *s_settle_timer;
static void dot_pulse(bool on)
{
    for (int i = 0; i < 2; i++) {
        lv_obj_t *d = s_ha_icon[i];
        if (!d) continue;
        bool running = lv_anim_get(d, dot_opa_cb) != NULL;
        if (on && !running) {
            lv_anim_t a;
            lv_anim_init(&a);
            lv_anim_set_var(&a, d);
            lv_anim_set_exec_cb(&a, dot_opa_cb);
            lv_anim_set_values(&a, LV_OPA_COVER, LV_OPA_20);
            lv_anim_set_time(&a, 500);
            lv_anim_set_playback_time(&a, 500);
            lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
            lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
            lv_anim_start(&a);
        } else if (!on && running) {
            lv_anim_del(d, dot_opa_cb);
            lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        }
    }
}

static void settle_cb(lv_timer_t *t)
{
    (void)t;
    lv_timer_pause(s_settle_timer);
    dot_pulse(false);
    s_status_quiet = s_ha_ok;
    status_icons_update();
}

static void update_dot_pulse(void)
{
    bool on = s_net_busy || s_offline;
    s_wifi_quiet = !s_offline;
    if (!s_settle_timer) {
        s_settle_timer = lv_timer_create(settle_cb, STATUS_SETTLE_MS, NULL);
        lv_timer_pause(s_settle_timer);
    }
    if (on) {
        lv_timer_pause(s_settle_timer);
        s_status_quiet = false;
        dot_pulse(true);
    } else {
        if (!s_ha_ok) dot_pulse(false);   /* error: red dot, steady */
        s_status_quiet = false;           /* fades (if fine) once settled */
        lv_timer_reset(s_settle_timer);
        lv_timer_resume(s_settle_timer);
    }
    status_icons_update();
}

static void ha_busy(bool busy)
{
    if (!lvgl_port_lock(0)) return;
    s_net_busy = busy;
    update_dot_pulse();
    lvgl_port_unlock();
}

static void show_status(ha_state_t state)
{
    s_offline = state == HA_STATE_OFFLINE;
    /* darker shades on the light background for contrast */
    const uint32_t ok  = s_light ? 0x0B4D22 : 0x2ECC71;
    const uint32_t bad = s_light ? 0x8E0E0E : 0xE74C3C;
    const uint32_t off = s_light ? 0x2B2E33 : 0x8A8F98;
    bool wifi = state != HA_STATE_OFFLINE;
    uint32_t ha = !wifi ? off : state == HA_STATE_ERROR ? bad : ok;   /* grey until connected */
    for (int i = 0; i < 2; i++) {
        if (!s_wifi_icon[i]) continue;
        lv_obj_set_style_text_color(s_wifi_icon[i], lv_color_hex(wifi ? ok : off), 0);
        lv_obj_set_style_bg_color(s_ha_icon[i], lv_color_hex(ha), 0);
    }
    s_ha_ok = wifi && state != HA_STATE_ERROR;   /* dot is green */
    update_dot_pulse();
}

/* HA echoes each write as a state change, sometimes late: one from an earlier tap that
 * arrives after the last write finished would undo the newer value (issue #43). So the
 * pending flags are only cleared once no write finished for HA_ECHO_HOLD_MS. LVGL task. */
static uint32_t s_settle_at;
static bool s_settling;
static void settle_poll(lv_timer_t *t)
{
    (void)t;
    if (!s_settling || lv_tick_elaps(s_settle_at) < HA_ECHO_HOLD_MS) return;
    s_settling = false;
    s_theme_pending = s_orient_pending = s_bri_pending = s_pres_pending = s_night_pending = s_autorot_pending = s_motion_pending = s_saver_pending = false;
}

/* Network task: the request finished and the state was re-read */
static void ha_update_done(bool ok, bool refresh)
{
    if (!lvgl_port_lock(0)) return;
    /* the local changes reached HA (or failed: the next poll brings HA's values back); HA's
     * values stay ignored a little longer, see settle_poll */
    s_settle_at = lv_tick_get();
    s_settling = true;
    if (!refresh) { lvgl_port_unlock(); return; }   /* a refresh still on its way stays busy */
    set_busy(false);
    s_refreshing = false;   /* errors show in the status icon and HA's log */
    s_view_pending = false;
    cfg_update();
    (void)ok;
    lvgl_port_unlock();
}

/* Network task: errors from the last poll */
/* Setup screen (issue #24): while the board has no name, a full-screen note naming the HA
 * helper to create. Not clickable: taps still reach the screen below. */
static lv_obj_t *s_setup, *s_setup_label;   /* the label: on ThingPulse child 0 is the background image */
static void setup_note(const char *text)   /* NULL hides it; call with the LVGL lock */
{
    if (!text) {
        if (s_setup) { lv_obj_del(s_setup); s_setup = s_setup_label = NULL; }
    } else {
        if (!s_setup) {
            s_setup = lv_obj_create(lv_layer_top());
            lv_obj_remove_style_all(s_setup);
            lv_obj_set_size(s_setup, LV_PCT(100), LV_PCT(100));
            set_screen_bg(s_setup, false);   /* the dark theme's background, whatever the theme */
            lv_obj_set_style_bg_opa(s_setup, LV_OPA_COVER, 0);
            lv_obj_set_style_pad_all(s_setup, 4, 0);   /* "screen_a1b2c3" fits 172 px */
            lv_obj_clear_flag(s_setup, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_SCROLLABLE);
            lv_obj_t *l = s_setup_label = lv_label_create(s_setup);
            lv_obj_set_width(l, LV_PCT(100));
            lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
            lv_obj_set_style_text_color(l, BSP_EPAPER ? lv_color_black() : lv_color_white(), 0);
            lv_obj_set_style_text_font(l, &lv_font_montserrat_22, 0);
            lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
            lv_obj_center(l);
        }
        lv_label_set_text(s_setup_label, text);
    }
}

static void ha_setup(const char *name_entity, const char *name)
{
    if (!lvgl_port_lock(0)) return;
    if (name && strcmp(name, s_board_name)) {
        snprintf(s_board_name, sizeof(s_board_name), "%s", name);
        cfg_update();
    }
    if (!name_entity) setup_note(NULL);
    else {
        const char *id = strchr(name_entity, '.');
        char t[200];
        snprintf(t, sizeof(t), "Board %s\n\nIn Home Assistant, create the text helper\n%s\nand set it to this board's name.",
                 id ? id + 1 : name_entity, name_entity);
        setup_note(t);
    }
    lvgl_port_unlock();
}

/* Dashboard / view modal: a full screen list that only closes by picking one. Shown when no
 * dashboard is chosen or HA doesn't have the chosen one, then for the picked dashboard's view.
 * Called with the LVGL lock held. */
static void dash_select(int i);
static void choose_pick_cb(lv_event_t *e)
{
    int i = (int)(intptr_t)lv_event_get_user_data(e);
    bool dashboards = lv_obj_get_user_data(s_choose) != NULL;
    if (dashboards && s_busy) return;       /* a refresh is under way: tap again in a moment */
    lv_obj_del_async(s_choose);             /* we are inside one of its rows */
    s_choose = NULL;
    if (dashboards) {
        s_ask_view = true;
        dash_select(i);
    } else if (i != s_cur_view) view_select(i);
}

static void choose_open(bool dashboards)
{
    if (s_choose) { lv_obj_del(s_choose); s_choose = NULL; }
    const layout_view_t *items = dashboards ? s_dashes : s_views;
    int n = dashboards ? s_ndash : s_nviews;
    lv_color_t text = s_light ? lv_color_hex(0x1C1C1E) : lv_color_white();

    s_choose = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_choose);
    lv_obj_set_size(s_choose, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(s_choose, lv_color_hex(s_light ? 0xF2F2F7 : 0x101317), 0);
    lv_obj_set_style_bg_opa(s_choose, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(s_choose, 8 + BSP_CORNER_PAD, 0);
    lv_obj_set_style_pad_row(s_choose, 6, 0);
    lv_obj_set_flex_flow(s_choose, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(s_choose, LV_OBJ_FLAG_CLICKABLE);   /* swallows taps and swipes */
    lv_obj_clear_flag(s_choose, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_user_data(s_choose, dashboards ? (void *)1 : NULL);

    lv_obj_t *t = lv_label_create(s_choose);
    lv_label_set_text(t, dashboards ? "Choose a dashboard" : "Choose a view");
    lv_obj_set_style_text_font(t, &CFG_F16, 0);
    lv_obj_set_style_text_color(t, text, 0);

    lv_obj_t *list = lv_obj_create(s_choose);
    lv_obj_remove_style_all(list);
    lv_obj_set_width(list, LV_PCT(100));
    lv_obj_set_flex_grow(list, 1);
    lv_obj_set_style_pad_row(list, 6, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_ACTIVE);
    for (int i = 0; i < n; i++) {
        lv_obj_t *r = lv_obj_create(list);
        lv_obj_remove_style_all(r);
        lv_obj_set_size(r, LV_PCT(100), CFG_PX(44));
        lv_obj_set_style_radius(r, 10, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(s_light ? 0xFFFFFF : 0x24282F), 0);
        lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(r, lv_color_hex(0x18BCF2), LV_STATE_PRESSED);
        lv_obj_set_style_border_color(r, lv_color_hex(s_light ? 0x000000 : 0xFFFFFF), LV_STATE_CHECKED);
        lv_obj_set_style_border_width(r, 3, LV_STATE_CHECKED);   /* the button-selected row */
        lv_obj_set_style_pad_hor(r, CFG_PX(10), 0);
        lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);
        if (!BSP_HAS_TOUCH && i == 0) lv_obj_add_state(r, LV_STATE_CHECKED);
        lv_obj_add_event_cb(r, choose_pick_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        lv_obj_t *l = lv_label_create(r);
        lv_obj_set_width(l, LV_PCT(100));
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_label_set_text(l, items[i].title[0] ? items[i].title : items[i].path);
        lv_obj_set_style_text_font(l, &CFG_F16, 0);
        lv_obj_set_style_text_color(l, text, 0);
        lv_obj_center(l);
    }
}

/* Without touch the buttons drive the chooser: PWR moves the frame to the next row, BOOT picks
 * it. The list is the chooser's second child; the selected row has LV_STATE_CHECKED. */
static lv_obj_t *choose_list(void) { return s_choose ? lv_obj_get_child(s_choose, 1) : NULL; }
static int choose_sel(lv_obj_t *list)
{
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(list); i++)
        if (lv_obj_has_state(lv_obj_get_child(list, i), LV_STATE_CHECKED)) return i;
    return 0;
}
static void choose_next(void)
{
    lv_obj_t *list = choose_list();
    int n = list ? lv_obj_get_child_cnt(list) : 0;
    if (!n) return;
    int i = choose_sel(list);
    lv_obj_clear_state(lv_obj_get_child(list, i), LV_STATE_CHECKED);
    lv_obj_t *r = lv_obj_get_child(list, (i + 1) % n);
    lv_obj_add_state(r, LV_STATE_CHECKED);
    lv_obj_scroll_to_view(r, LV_ANIM_OFF);
}
static void choose_pick(void)
{
    lv_obj_t *list = choose_list();
    if (!list || !lv_obj_get_child_cnt(list)) return;
    lv_event_send(lv_obj_get_child(list, choose_sel(list)), LV_EVENT_CLICKED, NULL);
}

/* Alarm keypad: one overlay for every alarm card. The digits live here until sent, then are
 * wiped; they are shown as stars. Called with the LVGL lock held (events, callbacks). */
#define PAD_MAX 10
static struct { lv_obj_t *root, *title, *dots; int pg, i, cmd, len; char digits[PAD_MAX + 1]; bool busy; } s_pad;

static void pad_close(void)
{
    if (s_pad.root) lv_obj_del_async(s_pad.root);
    memset(&s_pad, 0, sizeof(s_pad));
}

static void pad_show_dots(void)
{
    char st[PAD_MAX * 2 + 1] = "";
    for (int k = 0; k < s_pad.len; k++) strcat(st, "* ");
    lv_label_set_text(s_pad.dots, st[0] ? st : " ");
}

static void pad_cancel_cb(lv_event_t *e) { (void)e; pad_close(); }

static void pad_key_cb(lv_event_t *e)
{
    lv_obj_t *m = lv_event_get_target(e);
    uint32_t id = lv_btnmatrix_get_selected_btn(m);
    const char *t = id == LV_BTNMATRIX_BTN_NONE ? NULL : lv_btnmatrix_get_btn_text(m, id);
    if (!t || s_pad.busy) return;
    if (!strcmp(t, "C")) {
        if (s_pad.len) s_pad.digits[--s_pad.len] = 0;
    } else if (!strcmp(t, "OK")) {
        if (s_pad.pg >= PAGE_COUNT || s_pad.i >= ROWS(s_pad.pg) || KIND(s_pad.pg, s_pad.i) != LAYOUT_ALARM) { pad_close(); return; }
        s_pad.busy = true;
        lv_label_set_text(s_pad.title, "Sending...");
        ha_client_alarm(s_pad.pg, s_pad.i, (ha_alarm_cmd_t)s_pad.cmd, s_pad.digits);   /* copied there */
        memset(s_pad.digits, 0, sizeof(s_pad.digits));
        s_pad.len = 0;
    } else if (s_pad.len < PAD_MAX) {
        s_pad.digits[s_pad.len++] = t[0];
    }
    pad_show_dots();
}

static void alarm_pad_open(int pg, int i, int cmd)
{
    if (s_pad.root) return;
    memset(&s_pad, 0, sizeof(s_pad));
    s_pad.pg = pg; s_pad.i = i; s_pad.cmd = cmd;
    lv_color_t text = s_light ? lv_color_hex(0x1C1C1E) : lv_color_white();
    lv_obj_t *r = s_pad.root = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, LV_PCT(100), LV_PCT(100));
    lv_obj_set_style_bg_color(r, lv_color_hex(s_light ? 0xF2F2F7 : 0x101317), 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_pad_all(r, 8 + BSP_CORNER_PAD, 0);
    lv_obj_set_style_pad_row(r, 4, 0);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_COLUMN);
    lv_obj_add_flag(r, LV_OBJ_FLAG_CLICKABLE);          /* swallows taps and swipes */
    lv_obj_clear_flag(r, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *hd = lv_obj_create(r);
    lv_obj_remove_style_all(hd);
    lv_obj_set_size(hd, LV_PCT(100), CFG_PX(30));
    s_pad.title = lv_label_create(hd);
    lv_label_set_text(s_pad.title, cmd == HA_ALARM_DISARM ? "Enter code to disarm" : "Enter code to arm");
    lv_obj_set_style_text_font(s_pad.title, &CFG_F16, 0);
    lv_obj_set_style_text_color(s_pad.title, text, 0);
    lv_obj_align(s_pad.title, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *c = lv_label_create(hd);
    lv_label_set_text(c, "Cancel");
    lv_obj_set_style_text_font(c, &CFG_F16, 0);
    lv_obj_set_style_text_color(c, lv_color_hex(0x18BCF2), 0);
    lv_obj_align(c, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_flag(c, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_ADV_HITTEST);
    lv_obj_set_ext_click_area(c, 12);
    lv_obj_add_event_cb(c, pad_cancel_cb, LV_EVENT_CLICKED, NULL);

    s_pad.dots = lv_label_create(r);
    lv_obj_set_width(s_pad.dots, LV_PCT(100));
    lv_obj_set_style_text_align(s_pad.dots, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_font(s_pad.dots, &CFG_F20, 0);
    lv_obj_set_style_text_color(s_pad.dots, text, 0);
    lv_label_set_text(s_pad.dots, " ");

    static const char *MAP[] = { "1", "2", "3", "\n", "4", "5", "6", "\n", "7", "8", "9", "\n", "C", "0", "OK", "" };
    lv_obj_t *m = lv_btnmatrix_create(r);
    lv_btnmatrix_set_map(m, MAP);
    lv_btnmatrix_set_btn_ctrl_all(m, LV_BTNMATRIX_CTRL_NO_REPEAT | LV_BTNMATRIX_CTRL_CLICK_TRIG);   /* one digit per tap */
    lv_obj_set_width(m, LV_PCT(100));
    lv_obj_set_flex_grow(m, 1);
    lv_obj_set_style_pad_all(m, 0, 0);
    lv_obj_set_style_pad_gap(m, 6, 0);
    lv_obj_set_style_border_width(m, 0, 0);
    lv_obj_set_style_bg_opa(m, LV_OPA_TRANSP, 0);
    lv_obj_set_style_radius(m, 10, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(s_light ? 0xFFFFFF : 0x24282F), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(m, lv_color_hex(0x18BCF2), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_set_style_shadow_width(m, 0, LV_PART_ITEMS);
    lv_obj_set_style_text_font(m, &CFG_F20, LV_PART_ITEMS);
    lv_obj_set_style_text_color(m, text, LV_PART_ITEMS);
    lv_obj_add_event_cb(m, pad_key_cb, LV_EVENT_VALUE_CHANGED, NULL);
}

/* Result of a command (HA task): a refused one with the keypad open = wrong code, try again */
static void ha_alarm_result(int page, int row, bool ok)
{
    if (!lvgl_port_lock(0)) return;
    if (s_pad.root && s_pad.busy && s_pad.pg == page && s_pad.i == row) {
        if (ok) pad_close();
        else {
            s_pad.busy = false;
            lv_label_set_text(s_pad.title, "Wrong code, try again");
        }
    }
    lvgl_port_unlock();
}

/* The board's own settings, for helpers created after setup (network task) */
static void local_settings(ha_local_t *o)
{
    if (!lvgl_port_lock(0)) return;
    o->dark = !s_light;
    o->landscape = s_landscape;
    o->pres_on = s_pres_on;
    o->pres_secs = s_pres_secs;
    o->bri_pct = s_boot_bri;
    o->night = s_night;
    o->auto_rot = s_auto_rot;
    o->motion = s_motion_wake;
    o->saver = s_saver;
    o->night_pct = s_night_pct;
    o->timeout_s = s_timeout_s;
    o->page = s_page;
    snprintf(o->dash, sizeof(o->dash), "%s", s_dash_path);
    snprintf(o->view, sizeof(o->view), "%s", s_view_path);
    lvgl_port_unlock();
}

/* Setup portal (issue #15): how to reach it */
static void portal_shown(const char *ap)
{
    if (!lvgl_port_lock(0)) return;
    char t[160];
    snprintf(t, sizeof(t), "Setup\n\nJoin Wi-Fi\n%s\nthen open\n192.168.4.1", ap);
    setup_note(t);
    lvgl_port_unlock();
}

static void ha_errors(const char *errors)
{
    if (lvgl_port_lock(0)) {
        snprintf(s_last_errors, sizeof(s_last_errors), "%s", errors);
        load_err_update();
        lvgl_port_unlock();
    }
}

/* Refresh button: re-read all entities right away */
static void refresh_cb(lv_event_t *e)
{
    if (s_busy || s_swiped) return;
    s_refreshing = true;
    set_busy(true);
    ha_client_refresh();
}

/* Theme, brightness: kept on the board too, for boards without those HA helpers */
static void ui_save_u8(const char *key, uint8_t v)
{
    nvs_handle_t nv;
    if (nvs_open("ui", NVS_READWRITE, &nv) != ESP_OK) return;
    uint8_t old;
    if (nvs_get_u8(nv, key, &old) != ESP_OK || old != v) { nvs_set_u8(nv, key, v); nvs_commit(nv); }
    nvs_close(nv);
}

static void ui_save_u16(const char *key, uint16_t v)
{
    nvs_handle_t nv;
    if (nvs_open("ui", NVS_READWRITE, &nv) != ESP_OK) return;
    uint16_t old;
    if (nvs_get_u16(nv, key, &old) != ESP_OK || old != v) { nvs_set_u16(nv, key, v); nvs_commit(nv); }
    nvs_close(nv);
}

static void theme_set(bool light)
{
    if (BSP_EPAPER) light = true;     /* black on white reads best on e-paper */
    s_light = light;
    s_theme_known = true;
    ui_save_u8("light", s_light);
    s_theme_pending = true;           /* HA's old state from a poll under way is ignored */
    apply_theme();
    ha_client_set_theme(!s_light);
}

/* Entity on = dark theme, off = light theme. Offline/error keeps the current theme;
 * so does a state read while the button's change is still on its way. */
static void ha_state_changed(ha_state_t state)
{
    if (!lvgl_port_lock(0)) return;
    if (!s_theme_pending && (state == HA_STATE_ON || state == HA_STATE_OFF)) {
        s_light = BSP_EPAPER || state == HA_STATE_OFF;
        s_theme_known = true;
        ui_save_u8("light", s_light);
    }
    if (state == HA_STATE_LOCAL) s_theme_known = true;   /* no helper: the board's own theme */
    if (state == HA_STATE_UNKNOWN && !s_theme_pending) s_theme_known = false;
    s_offline_state = state == HA_STATE_OFFLINE;
    load_err_update();
    apply_theme();
    show_status(state);
    lvgl_port_unlock();
}

/* Colours of the screen and panel for s_light.
 * Must be called with the LVGL lock held. */
static void apply_theme(void)
{
    if (!s_cfg) return;
    set_screen_bg(lv_scr_act(), s_light);
    apply_panel_theme(s_light);
    apply_temp_theme(s_light);
}

/* Backlight follows input_number.dev_brightness, mapped from its min..max to
 * 5-100 % (5 % floor so the screen never goes fully dark). */

static void ha_brightness_changed(float value, float min, float max)
{
    ESP_LOGI(TAG, "brightness %.1f (range %.1f-%.1f)", (double)value, (double)min, (double)max);
    s_bri_min = min;
    s_bri_max = max;
    if (!s_bri_pending) {
        float span = max - min;
        if (span > 0) {
            s_boot_bri = (uint8_t)LV_CLAMP(5, (int)((value - min) * 100.0f / span + 0.5f), 100);
            ui_save_u8("bri", s_boot_bri);
        }
    }

    if (!lvgl_port_lock(0)) return;
    screen_apply();   /* night / idle decide what actually shows */
    cfg_update();
    lvgl_port_unlock();
}

static esp_err_t app_lvgl_init(void)
{
    /* Initialize LVGL */
    const lvgl_port_cfg_t lvgl_cfg = {
        .task_priority = 4,       /* LVGL task priority */
        .task_stack = BSP_LVGL_STACK,  /* LVGL task stack size */
        .task_affinity = -1,      /* LVGL task pinned to core (-1 is no affinity) */
        .task_max_sleep_ms = 500, /* Maximum sleep in LVGL task */
        .timer_period_ms = 5      /* LVGL timer tick period in ms */
    };
    ESP_RETURN_ON_ERROR(lvgl_port_init(&lvgl_cfg), TAG, "LVGL port initialization failed");

    /* Add LCD screen */
    ESP_LOGD(TAG, "Add LCD screen");
    lvgl_port_display_cfg_t disp_cfg = {
        .io_handle = io_handle,
        .panel_handle = panel_handle,
        .buffer_size = EXAMPLE_LCD_H_RES * EXAMPLE_LCD_DRAW_BUFF_HEIGHT,
        .double_buffer = EXAMPLE_LCD_DRAW_BUFF_DOUBLE,
        .hres = EXAMPLE_LCD_H_RES,
        .vres = EXAMPLE_LCD_V_RES,
        .monochrome = false,
        /* Rotation values must be same as used in esp_lcd for initial settings of the screen */
        .rotation = {
            .swap_xy = false,
            .mirror_x = false,
            .mirror_y = false,
        },
        .flags = {
            .buff_dma = true,
            .sw_rotate = BSP_EPAPER,   /* the e-paper driver can't swap or mirror: LVGL turns the picture */
#if LVGL_VERSION_MAJOR >= 9
            .swap_bytes = true,
#endif
        }};
#if EXAMPLE_DISPLAY_ROTATION == 90
    disp_cfg.rotation.swap_xy = true;
    disp_cfg.rotation.mirror_x = true;
    disp_cfg.rotation.mirror_y = false;
    PANEL_GAP(BSP_PANEL_GAP_Y, BSP_PANEL_GAP_X);
#elif EXAMPLE_DISPLAY_ROTATION == 180
    disp_cfg.rotation.swap_xy = false;
    disp_cfg.rotation.mirror_x = true;
    disp_cfg.rotation.mirror_y = true;
    PANEL_GAP(BSP_PANEL_GAP_X, BSP_PANEL_GAP_Y);
#elif EXAMPLE_DISPLAY_ROTATION == 270
    disp_cfg.rotation.swap_xy = true;
    disp_cfg.rotation.mirror_x = false;
    disp_cfg.rotation.mirror_y = true;
    PANEL_GAP(BSP_PANEL_GAP_Y, BSP_PANEL_GAP_X);
#else
    PANEL_GAP(BSP_PANEL_GAP_X, BSP_PANEL_GAP_Y);
#endif
#if BSP_EVEN_AREAS
    disp_cfg.rounder_cb = even_area;
#endif
    lvgl_disp = lvgl_port_add_disp(&disp_cfg);

    /* Add touch input (for selected screen) */
    const lvgl_port_touch_cfg_t touch_cfg = {
        .disp = lvgl_disp,
        .handle = touch_handle,
    };
    if (touch_handle) lvgl_touch_indev = lvgl_port_add_touch(&touch_cfg);   /* none on the e-paper board */

    return ESP_OK;
}


/* ---- BOOT button (GPIO9, low when pressed): next page on the visible screen, wrapping
 * around, on release. Polled from an LVGL timer, so the UI is touched in the LVGL task. */

static bool s_btn_woke;   /* this press woke the screen: its release does nothing */

#define BUTTON_SETUP_MS 3000   /* holding BOOT this long restarts into the setup portal */

static void button_poll(lv_timer_t *t)
{
    static bool was_down = false;
    static uint32_t down_since;
    bool down = gpio_get_level(BUTTON_GPIO) == 0;
    if (down && !was_down) down_since = lv_tick_get();
    static bool leaving;   /* portal: restart once BOOT is let go (held at boot = portal again) */
    if (s_in_portal) {
        if (leaving && !down) { ESP_LOGI(TAG, "leaving setup mode"); esp_restart(); }
        if (down && !was_down) down_since = lv_tick_get();
        if (down && was_down && !leaving && lv_tick_elaps(down_since) >= BUTTON_SETUP_MS) {
            if (prov_ready()) { leaving = true; setup_note("Release the button to leave setup"); }
            /* not set up yet: stay, the screen keeps showing how to connect */
        }
        was_down = down;
        return;
    }
    if (down && was_down && lv_tick_elaps(down_since) >= BUTTON_SETUP_MS) {
        ESP_LOGI(TAG, "BOOT held, restarting into setup mode");
        setup_note("Setup mode...");
        lv_refr_now(NULL);
#if BSP_EPAPER
        vTaskDelay(pdMS_TO_TICKS(2500));   /* let the panel show it before the restart */
#endif
        prov_request_portal("");
        esp_restart();
    }
    if (down && !was_down) dots_show();   /* a press shows the status line for a while */
    if (down && !was_down && screen_wake()) { was_down = true; s_btn_woke = true; return; }
    if (!down && was_down && s_btn_woke) { s_btn_woke = false; was_down = false; return; }
    if (!down && was_down) {   /* act on release, not on press */
        if (!BSP_HAS_TOUCH && s_choose) choose_pick();
        else if (s_cfg_open) { if (s_cfg_scr != CS_HOME) cfg_back(); else cfg_slide_to(false); }
        else if (PAGE_COUNT) show_page((s_page + 1) % PAGE_COUNT);
    }
    was_down = down;
}

#ifdef BSP_BUTTON2_GPIO
/* ---- second button (e-paper board: PWR): previous page, wrapping around; in the config
 * panel it goes back like BOOT */
#define BUTTON_OFF_MS 3000   /* holding PWR this long turns the board off (issue #124) */
static void button2_poll(lv_timer_t *t)
{
    static bool was_down = false, woke = false;
    static uint32_t down_since;
    bool down = gpio_get_level(BSP_BUTTON2_GPIO) == 0;
    if (down && !was_down) down_since = lv_tick_get();
#if BSP_HAS_POWER_OFF
    if (down && was_down && lv_tick_elaps(down_since) >= BUTTON_OFF_MS) {
        ESP_LOGI(TAG, "PWR held, turning off");
        setup_note("Off\n\nPress PWR to turn on");
        lv_refr_now(NULL);
#if BSP_EPAPER
        vTaskDelay(pdMS_TO_TICKS(2500));   /* let the panel show it */
#endif
        bsp_power_off();
    }
#endif
    if (down && !was_down) dots_show();
    if (down && !was_down && screen_wake()) { was_down = true; woke = true; return; }
    if (!down && was_down && woke) { woke = false; was_down = false; return; }
    if (!down && was_down) {
        if (s_choose) choose_next();
        else if (s_cfg_open) { if (s_cfg_scr != CS_HOME) cfg_back(); else cfg_slide_to(false); }
        else if (PAGE_COUNT) show_page((s_page + PAGE_COUNT - 1) % PAGE_COUNT);
    }
    was_down = down;
}
#endif

/* #114: light sleep switches every pin to its sleep setup (input and pull-up off), so a
 * button kept its normal setup and a press wakes the chip at once */
static void button_keep_awake(gpio_num_t pin)
{
#if CONFIG_PM_ENABLE
    gpio_sleep_sel_dis(pin);
    gpio_wakeup_enable(pin, GPIO_INTR_LOW_LEVEL);
    esp_sleep_enable_gpio_wakeup();
#else
    (void)pin;
#endif
}

static void button_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);
    button_keep_awake(BUTTON_GPIO);
    lv_timer_create(button_poll, 30, NULL);  /* 30 ms polling also debounces */
#ifdef BSP_BUTTON2_GPIO
    io.pin_bit_mask = 1ULL << BSP_BUTTON2_GPIO;
    gpio_config(&io);
    button_keep_awake(BSP_BUTTON2_GPIO);
    lv_timer_create(button2_poll, 30, NULL);
#endif
}

/* ---- Orientation: portrait (172x320) or landscape (320x172), kept in NVS ---------- */
static void apply_rotation(void)
{
    /* the panel's 172 px side sits 34 px into the controller's 240 px RAM: centred, so the
     * same gap holds when mirrored (180/270) */
    if (BSP_PANEL_GAP_X || BSP_PANEL_GAP_Y) {
        if (s_rot & 1) esp_lcd_panel_set_gap(panel_handle, BSP_PANEL_GAP_Y, BSP_PANEL_GAP_X);
        else esp_lcd_panel_set_gap(panel_handle, BSP_PANEL_GAP_X, BSP_PANEL_GAP_Y);
    }
    lv_disp_set_rotation(lvgl_disp, (lv_disp_rot_t)s_rot);
}

static void orient_save(void)
{
    nvs_handle_t nv;                        /* boot in the last orientation, before HA answers */
    if (nvs_open("ui", NVS_READWRITE, &nv) == ESP_OK) {
        nvs_set_u8(nv, "landscape", s_landscape);
        nvs_set_u8(nv, "rot", s_rot);
        nvs_set_u8(nv, "auto_rot", s_auto_rot);
        nvs_set_u8(nv, "motion", s_motion_wake);
        nvs_set_u8(nv, "saver", s_saver);
        nvs_set_u8(nv, "fps", s_show_fps);
        nvs_set_u8(nv, "touch", s_show_touch);
        nvs_commit(nv);
        nvs_close(nv);
    }
}

static void rot_set(uint8_t rot);
static void rot_test(int rot) { rot_set((uint8_t)rot); }
static void theme_test(int light) { if (light != s_light) theme_set(light); }

/* Turn to rotation rot (0..3): a 180 degree turn only redraws, a turn between portrait and
 * landscape rebuilds the UI. LVGL task. */
static void rot_set(uint8_t rot)
{
    if (rot == s_rot) return;
    bool land = rot & 1;
    s_rot = rot;
    if (land == s_landscape) {
        orient_save();
        apply_rotation();
        lv_obj_invalidate(lv_scr_act());
        return;
    }
    bool was_open = s_cfg_open;
    s_landscape = land;
    orient_save();
    apply_rotation();
    create_ui();
    if (was_open) { lv_obj_set_y(s_cfg, 0); s_cfg_open = true; }
    ui_refill();
    lv_obj_invalidate(lv_scr_act());
}

/* Rebuild the UI in the orientation HA asked for. Runs in the LVGL task via lv_async_call
 * (also because the button that started a toggle is deleted by the rebuild). */
static void orient_apply(void *arg)
{
    bool want = (bool)(intptr_t)arg;
    if (want == s_landscape) return;
    rot_set(want ? LV_DISP_ROT_90 : LV_DISP_ROT_NONE);
}

/* ---- Auto-rotate: the IMU's gravity vector picks one of the 4 rotations. Lying flat (or
 * tilted in between) keeps the current one; a new one is taken once it held for a while. */
#define IMU_POLL_MS    100
#define IMU_HOLD_MS    1500   /* face down, before the screen goes off */
#define IMU_ROT_MS     500    /* held in a new direction, before the screen turns */
/* Rotation the board is held in, or -1 when flat or ambiguous. Raw values, 4 g range. */
#if BSP_HAS_IMU
static int imu_rotation(int ax, int ay, int az)
{
    int axa = abs(ax), aya = abs(ay), aza = abs(az);
    int inplane = axa > aya ? axa : aya;
    if (inplane < 4096 || aza > inplane) return -1;          /* < 0.5 g upright, or flat-ish */
    if (axa * 2 < aya * 3 && aya * 2 < axa * 3) return -1;   /* near a diagonal */
    if (aya > axa) return ay < 0 ? LV_DISP_ROT_NONE : LV_DISP_ROT_180;
    return ax > 0 ? LV_DISP_ROT_270 : LV_DISP_ROT_90;
}

/* Motion wake (issue #58): moving the board lights the screen like a touch; lying face down
 * for IMU_HOLD_MS turns it off until it is turned over again. LVGL task. */
static void imu_motion(const qmi8658_data_t *d)
{
    static int prev[3];
    static bool have_prev, cand;
    static uint32_t since;
    int acc[3] = {d->acc_x, d->acc_y, d->acc_z}, gyr[3] = {d->gyr_x, d->gyr_y, d->gyr_z};
    bool moved = have_prev && imu_moved(prev, acc, gyr);
    memcpy(prev, acc, sizeof(prev));
    have_prev = true;
    if (!s_motion_wake) { s_face_down = cand = false; return; }
    bool down = !strcmp(imu_orientation(acc[0], acc[1], acc[2]), "face_down");
    if (down != cand) { cand = down; since = lv_tick_get(); }
    bool face_down = down && (s_face_down || lv_tick_elaps(since) >= IMU_HOLD_MS);
    if (face_down != s_face_down) {
        ESP_LOGI(TAG, "face %s", face_down ? "down: screen off" : "up");
        s_face_down = face_down;
        screen_apply();
    }
    if (moved && !s_face_down) screen_wake();
}

static void imu_poll(lv_timer_t *t)
{
    static int cand = -1;
    static uint32_t since;
    static int silent;
    qmi8658_data_t d;
    if (!bsp_qmi8658_read_data(&d)) {
        /* no sample for 2 s: the IMU lost its settings (a restart caught it mid-reset) */
        if (++silent * IMU_POLL_MS >= 2000) {
            silent = 0;
            ESP_LOGW(TAG, "IMU silent, configuring it again");
            bsp_qmi8658_configure();
        }
        return;
    }
    silent = 0;
    ha_client_set_imu(d.acc_x, d.acc_y, d.acc_z, d.gyr_x, d.gyr_y, d.gyr_z);   /* HA sensors, #39 */
    imu_motion(&d);
    if (!s_auto_rot) { cand = -1; return; }
    int r = imu_rotation(d.acc_x, d.acc_y, d.acc_z);
    if (r != cand) {
        ESP_LOGD(TAG, "imu %d %d %d -> %d", d.acc_x, d.acc_y, d.acc_z, r);
        cand = r;
        since = lv_tick_get();
        return;
    }
    if (r < 0 || r == s_rot || lv_tick_elaps(since) < IMU_ROT_MS) return;
    ESP_LOGI(TAG, "auto-rotate to %d deg", r * 90);
    bool land = r & 1;
    if (land != s_landscape) { s_orient_pending = true; ha_client_set_landscape(land); }
    rot_set((uint8_t)r);
}

static void imu_init(i2c_master_bus_handle_t bus)
{
    bsp_qmi8658_init(bus);
    lv_timer_create(imu_poll, IMU_POLL_MS, NULL);
}
#else
static void imu_init(i2c_master_bus_handle_t bus) { (void)bus; }   /* no IMU on this board */
#endif

static void auto_rot_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    s_auto_rot = !s_auto_rot;
    orient_save();
    s_autorot_pending = true;
    ha_client_set_auto_rotate(s_auto_rot);
    cfg_update();
}

static void motion_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    s_motion_wake = !s_motion_wake;
    orient_save();
    s_motion_pending = true;
    ha_client_set_motion_wake(s_motion_wake);
    screen_apply();
    cfg_update();
}

/* LVGL's performance monitor (CONFIG_LV_USE_PERF_MONITOR) puts its label on the system
 * layer when it first draws; it's always counted, only shown while "Show FPS" is on */
static void fps_apply(lv_timer_t *t)
{
    (void)t;
    lv_obj_t *sys = lv_layer_sys();
    for (uint32_t i = 0; i < lv_obj_get_child_cnt(sys); i++) {
        lv_obj_t *o = lv_obj_get_child(sys, i);
        if (!lv_obj_check_type(o, &lv_label_class)) continue;
        if (s_show_fps) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    }
}

static void fps_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    s_show_fps = !s_show_fps;
    orient_save();
    fps_apply(NULL);
    cfg_update();
}

static void saver_cb(lv_event_t *e)
{
    (void)e;
    if (s_swiped) return;
    s_saver = !s_saver;
    orient_save();
    s_saver_pending = true;
    ha_client_set_screensaver(s_saver);
    screen_apply();
    cfg_update();
}

/* HA's screensaver helper (LVGL task) */
static void saver_apply(void *arg)
{
    bool on = arg != NULL;
    if (s_saver_pending || on == s_saver) return;
    s_saver = on;
    orient_save();
    screen_apply();
    cfg_update();
}

/* Network task: the screensaver helper's state */
static void ha_saver_changed(bool on)
{
    if (!lvgl_port_lock(0)) return;
    if (!s_saver_pending) lv_async_call(saver_apply, (void *)(intptr_t)on);
    lvgl_port_unlock();
}

/* HA's motion wake helper (LVGL task) */
static void motion_apply(void *arg)
{
    bool on = arg != NULL;
    if (s_motion_pending || on == s_motion_wake) return;
    s_motion_wake = on;
    orient_save();
    screen_apply();
    cfg_update();
}

/* Network task: the motion wake helper's state */
static void ha_motion_changed(bool on)
{
    if (!BSP_HAS_IMU) return;   /* no IMU: the helper changes nothing */
    if (!lvgl_port_lock(0)) return;
    if (!s_motion_pending) lv_async_call(motion_apply, (void *)(intptr_t)on);
    lvgl_port_unlock();
}

/* HA's auto-rotate helper (LVGL task) */
static void autorot_apply(void *arg)
{
    bool on = arg != NULL;
    if (s_autorot_pending || on == s_auto_rot) return;
    s_auto_rot = on;
    orient_save();
    cfg_update();
}

/* Network task: the auto-rotate helper's state */
static void ha_autorot_changed(bool on)
{
    if (!BSP_HAS_IMU) return;   /* no IMU: the helper changes nothing */
    if (!lvgl_port_lock(0)) return;
    if (!s_autorot_pending) lv_async_call(autorot_apply, (void *)(intptr_t)on);
    lvgl_port_unlock();
}

/* Network task: orientation entity state */
static void ha_landscape_changed(bool landscape)
{
    if (!lvgl_port_lock(0)) return;
    if (!s_auto_rot && !s_orient_pending && landscape != s_landscape) lv_async_call(orient_apply, (void *)(intptr_t)landscape);
    lvgl_port_unlock();
}

/* Network task: the dashboard's views and the one shown */
static void ha_views_changed(const layout_view_t *views, int n, int current)
{
    if (!lvgl_port_lock(0)) return;
    if (n != s_nviews || current != s_cur_view || memcmp(s_views, views, n * sizeof(*views)))
    memcpy(s_views, views, n * sizeof(*views));
    s_nviews = n;
    s_cur_view = current;
    cfg_update();
    if (s_ask_view && n > 0) {        /* setup: the dashboard picked in the modal -> its views */
        s_ask_view = false;
        choose_open(false);
    }
    lvgl_port_unlock();
}

/* Show view i: its dashboard sections become the main pages (from the first one) and the
 * panel closes once they are there; remembered across reboots. Also the serial 'V' command. */
static void view_select(int i)
{
    if (s_busy || i < 0 || i >= s_nviews || i == s_cur_view) return;
    ESP_LOGI(TAG, "view %d '%s'", i, s_views[i].path);
    snprintf(s_view_path, sizeof(s_view_path), "%s", s_views[i].path);
    nvs_handle_t nv;
    if (nvs_open("ui", NVS_READWRITE, &nv) == ESP_OK) {
        nvs_set_str(nv, "view", s_view_path);
        nvs_commit(nv);
        nvs_close(nv);
    }
    s_view_pending = true;
    set_busy(true);
    cfg_update();
    ha_client_hold_next();
    ha_client_set_view(s_view_path);
    s_ha_page = 0;
    ha_client_set_nav(s_dash_path, s_view_path, 0);
}

static void view_pick_cb(lv_event_t *e) { view_select((int)(intptr_t)lv_event_get_user_data(e)); cfg_show(CS_HOME); }

/* Network task: HA's dashboards and the one shown */
static void ha_dashes_changed(const layout_view_t *dashes, int n, int current)
{
    if (!lvgl_port_lock(0)) return;
    if (n != s_ndash || current != s_cur_dash || memcmp(s_dashes, dashes, n * sizeof(*dashes)))
    memcpy(s_dashes, dashes, n * sizeof(*dashes));
    s_ndash = n;
    s_cur_dash = current;
    cfg_update();
    /* no dashboard chosen, or one HA doesn't have: the dashboard modal (not while a change
     * is on its way, nor over the board-name setup screen; retried every refresh) */
    if (n > 0 && (!s_dash_path[0] || current < 0) && !s_view_pending && !s_setup && !s_choose)
        choose_open(true);
    else if (s_choose && lv_obj_get_user_data(s_choose) && s_dash_path[0] && current >= 0) {
        lv_obj_del(s_choose);              /* HA's dashboard helper chose one meanwhile */
        s_choose = NULL;
    }
    lvgl_port_unlock();
}

/* Show dashboard i from its first view; remembered across reboots */
static void dash_select(int i)
{
    if (s_busy || i < 0 || i >= s_ndash || i == s_cur_dash) return;
    ESP_LOGI(TAG, "dashboard %d '%s'", i, s_dashes[i].path);
    snprintf(s_dash_path, sizeof(s_dash_path), "%s", s_dashes[i].path);
    s_view_path[0] = 0;
    nvs_handle_t nv;
    if (nvs_open("ui", NVS_READWRITE, &nv) == ESP_OK) {
        nvs_set_str(nv, "dash", s_dash_path);
        nvs_set_str(nv, "view", s_view_path);
        nvs_commit(nv);
        nvs_close(nv);
    }
    s_cur_dash = i;                       /* shown at once; only the view is loading */
    s_cur_view = -1;
    s_view_pending = true;
    set_busy(true);
    cfg_update();
    ha_client_hold_next();
    ha_client_set_dashboard(s_dash_path, s_view_path);
    s_ha_page = 0;
    ha_client_set_nav(s_dash_path, s_view_path, 0);
}

static bool dash_same(const char *a, const char *b) { return !strcmp(a, b); }

/* HA's dashboard / view / page entities (LVGL task): follow them when they differ */
static struct { char dash[32], view[32]; bool dash_ok, view_ok; int page; bool queued; } s_nav_in;

static void nav_apply(void *arg);
static void nav_retry_cb(lv_timer_t *t) { nav_apply(NULL); }

static void nav_apply(void *arg)
{
    s_nav_in.queued = false;
    if (s_view_pending || s_busy) {                /* a change or refresh is under way: later */
        s_nav_in.queued = true;
        lv_timer_t *t = lv_timer_create(nav_retry_cb, 1000, NULL);
        lv_timer_set_repeat_count(t, 1);
        return;
    }
    const char *dash = s_nav_in.dash_ok ? s_nav_in.dash : s_dash_path;
    const char *view = s_nav_in.view_ok ? s_nav_in.view : s_view_path;
    int page = s_nav_in.page;
    if (page >= 0) s_ha_page = page;
    bool dash_new = !dash_same(dash, s_dash_path);
    if (dash_new || strcmp(view, s_view_path)) {
        ESP_LOGI(TAG, "HA: dashboard '%s', view '%s', page %d", dash, view, page + 1);
        if (dash_new) snprintf(s_dash_path, sizeof(s_dash_path), "%s", dash);
        snprintf(s_view_path, sizeof(s_view_path), "%s", view);
        nvs_handle_t nv;
        if (nvs_open("ui", NVS_READWRITE, &nv) == ESP_OK) {
            nvs_set_str(nv, "dash", s_dash_path);
            nvs_set_str(nv, "view", s_view_path);
            nvs_commit(nv);
            nvs_close(nv);
        }
        if (dash_new) {                   /* known from the list: shown at once */
            s_cur_dash = -1;
            for (int k = 0; k < s_ndash; k++) if (dash_same(s_dashes[k].path, s_dash_path)) s_cur_dash = k;
        }
        s_cur_view = -1;
        s_view_pending = true;
        s_boot_page = page >= 0 ? page : -1;      /* applied once the new pages exist */
        set_busy(true);
        cfg_update();
        ha_client_hold_next();
        ha_client_set_dashboard(s_dash_path, s_view_path);
    } else if (page >= 0 && !PAGE_COUNT) {
        s_boot_page = page;                        /* no pages yet */
    } else if (page >= 0 && page != s_page) {
        ESP_LOGI(TAG, "HA: page %d", page + 1);
        if (s_pres_on) pres_touch();              /* stay there for a full interval */
        show_page(page);
    }
}

/* Network task */
static void ha_nav_changed(const char *dash, const char *view, int page)
{
    if (!lvgl_port_lock(0)) return;
    s_nav_in.dash_ok = dash != NULL;
    s_nav_in.view_ok = view != NULL;
    snprintf(s_nav_in.dash, sizeof(s_nav_in.dash), "%s", dash ? dash : "");
    snprintf(s_nav_in.view, sizeof(s_nav_in.view), "%s", view ? view : "");
    s_nav_in.page = page;
    if (!s_nav_in.queued) { s_nav_in.queued = true; lv_async_call(nav_apply, NULL); }
    lvgl_port_unlock();
}

static void dash_pick_cb(lv_event_t *e) { dash_select((int)(intptr_t)lv_event_get_user_data(e)); cfg_show(CS_HOME); }

/* After a rebuild: the theme, the refresh/view busy state and the last known values of every
 * card, instead of empty cards until HA answers again. Must be called with the LVGL lock held. */
static void ui_refill(void)
{
    apply_theme();
    set_busy(s_busy);
    ha_client_replay();
}

/* Orientation button: toggle the HA entity; the layout follows when HA reports it */
static void orient_cb(lv_event_t *e)
{
    if (s_swiped) return;
    bool want = !s_landscape;
    s_orient_pending = true;          /* HA's old state from a poll under way is ignored */
    ha_client_set_landscape(want);
    lv_async_call(orient_apply, (void *)(intptr_t)want);   /* this button is deleted by it */
}

/* Network task: a new layout from the dashboard (or the NVS cache). Rebuilds the UI right
 * away, before the values for it arrive; keeps the current page when it still exists. */
/* Network task: a card's icon changed */
static void ha_icon_changed(int page, int row, const char *icon)
{
    if (!lvgl_port_lock(0)) return;
    if (page >= 0 && page < LAYOUT_MAX_PAGES && row >= 0 && row < LAYOUT_MAX_ROWS) {
        snprintf(s_icon_name[page][row], sizeof(s_icon_name[page][row]), "%s", icon);
        if (page < PAGE_COUNT && row < ROWS(page)) {
            icon_show(page, row);
            if (KIND(page, row) == LAYOUT_VALUES) icon_place(page, row);   /* hidden again if no room */
        }
    }
    lvgl_port_unlock();
}

/* Network task: the view's theme colours. A change redraws everything in them. */
static void ha_theme_changed(const ha_theme_t *theme)
{
    if (!lvgl_port_lock(0)) return;
    if (memcmp(theme, &s_ha_theme, sizeof(s_ha_theme))) {
        ESP_LOGI(TAG, "HA theme colours: dark 0x%02x, light 0x%02x", theme->has[0], theme->has[1]);
        s_ha_theme = *theme;
        nvs_handle_t nv;
        if (nvs_open("ui", NVS_READWRITE, &nv) == ESP_OK) {
            nvs_set_blob(nv, "theme", &s_ha_theme, sizeof(s_ha_theme));
            nvs_commit(nv);
            nvs_close(nv);
        }
        bool was_open = s_cfg_open;
        create_ui();
        if (was_open) { lv_obj_set_y(s_cfg, 0); s_cfg_open = true; }
        ui_refill();
        lv_obj_invalidate(lv_scr_act());
    }
    lvgl_port_unlock();
}

static void ha_layout_changed(const ha_layout_t *layout)
{
    if (!lvgl_port_lock(0)) return;
    bool was_open = s_cfg_open && !s_view_pending;   /* a new view: show its pages */
    bool switched = s_view_pending;
    if (s_view_pending) s_page = 0;
    s_view_pending = false;               /* the new view is here with its data: taps and swipes work */
    s_layout = *layout;
    memset(s_icon_name, 0, sizeof(s_icon_name));   /* rows changed: HA sends them again */
    s_sv_wx_key = s_sv_cal_key = -1;   /* screensaver: take the first cards of the new layout */
    s_sv_wx_text[0] = 0; s_sv_nev = 0;
    free_card_data();
    create_ui();   /* keeps the current page when it still exists */
    if (was_open) { lv_obj_set_y(s_cfg, 0); s_cfg_open = true; }
    ui_refill();
    if (switched) cfg_update();
    lv_obj_invalidate(lv_scr_act());
    lvgl_port_unlock();
}

static void test_tap(int x, int y)
{
    ESP_LOGI(TAG, "test tap %d,%d", x, y);
    if (s_notify && !lv_obj_has_flag(s_notify, LV_OBJ_FLAG_HIDDEN)) {   /* top layer first, like a touch */
        lv_area_t a;
        lv_obj_get_coords(s_notify, &a);
        if (x >= a.x1 && x <= a.x2 && y >= a.y1 && y <= a.y2) { lv_event_send(s_notify, LV_EVENT_CLICKED, NULL); return; }
    }
    if (s_cfg_open) {                     /* config panel: click the object under the point */
        lv_point_t p = { x, y };
        lv_obj_t *o = lv_indev_search_obj(s_cfg, &p);
        while (o && !lv_obj_has_flag(o, LV_OBJ_FLAG_CLICKABLE)) o = lv_obj_get_parent(o);
        if (o) lv_event_send(o, LV_EVENT_CLICKED, NULL);
        return;
    }
    value_tap((lv_point_t){ x, y });
}

/* ---- Settings changed from HA's ESPHome entities (issue #77 step 2) ----
 * Applied like the board's own controls: NVS, the HA helper (so the two agree), the screen. */
typedef struct { esphome_setting_t setting; float value; char text[]; } esphome_cmd_t;

static void esphome_apply(void *arg)   /* LVGL task */
{
    esphome_cmd_t *c = arg;
    bool on = c->value != 0;
    int v = (int)(c->value + 0.5f);
    switch (c->setting) {
    case ES_DARK:
        if (on == s_light) theme_set(!on);
        break;
    case ES_LANDSCAPE:
        if (on == s_landscape) break;
        s_orient_pending = true;
        ha_client_set_landscape(on);
        orient_apply((void *)(intptr_t)on);
        break;
    case ES_PRES:
    case ES_PRES_SECS:
        if (c->setting == ES_PRES) s_pres_on = on;
        else s_pres_secs = (uint16_t)LV_MAX(1, v);
        pres_touch();
        cfg_update();
        pres_changed();
        break;
    case ES_BRIGHTNESS:
        s_boot_bri = (uint8_t)LV_MIN(100, LV_MAX(5, v));   /* never dark, as on the board */
        ui_save_u8("bri", s_boot_bri);
        s_bri_pending = true;
        ha_client_set_brightness(s_bri_min + s_boot_bri * (s_bri_max - s_bri_min) / 100.0f);
        screen_apply();
        cfg_update();
        break;
    case ES_NIGHT: s_night = on; night_changed(); break;
    case ES_NIGHT_BRI: s_night_pct = (uint8_t)LV_MIN(100, LV_MAX(0, v)); night_changed(); break;
    case ES_SCR_TO: s_timeout_s = (uint16_t)LV_MIN(3600, LV_MAX(0, v)); night_changed(); break;
    case ES_AUTOROT:
        if (!BSP_HAS_IMU) break;
        s_auto_rot = on;
        orient_save();
        s_autorot_pending = true;
        ha_client_set_auto_rotate(on);
        cfg_update();
        break;
    case ES_MOTION:
        if (!BSP_HAS_IMU) break;
        s_motion_wake = on;
        orient_save();
        s_motion_pending = true;
        ha_client_set_motion_wake(on);
        screen_apply();
        cfg_update();
        break;
    case ES_PAGE:
        show_page(v - 1);
        break;
    case ES_DASH: dash_select(v); break;
    case ES_VIEW: view_select(v); break;
    case ES_NOTIFY:
        if (c->text[0]) {
            char *t = strdup(c->text);
            if (t) notify_show(t);       /* frees t */
        } else notify_dismiss();
        break;
    case ES_SAVER:
        s_saver = on;
        orient_save();
        s_saver_pending = true;
        ha_client_set_screensaver(on);
        screen_apply();
        cfg_update();
        break;
    default:
        break;
    }
    free(c);
}

/* ESPHome API task: hand the change to the LVGL task */
static void esphome_cmd(esphome_setting_t setting, float value, const char *text)
{
    size_t n = strlen(text ? text : "") + 1;
    esphome_cmd_t *c = malloc(sizeof(*c) + n);
    if (!c) return;
    c->setting = setting;
    c->value = value;
    memcpy(c->text, text ? text : "", n);
    if (lvgl_port_lock(0)) {
        lv_async_call(esphome_apply, c);
        lvgl_port_unlock();
    } else free(c);
}

/* ESPHome API task: the dashboards, views, page and notification for HA's entities */
static void esphome_board(esphome_board_t *o)
{
    if (!lvgl_port_lock(0)) return;
    o->ndash = LV_MIN(s_ndash, ESPHOME_MAX_OPTIONS);
    o->nview = LV_MIN(s_nviews, ESPHOME_MAX_OPTIONS);
    o->cur_dash = s_cur_dash < o->ndash ? s_cur_dash : -1;
    o->cur_view = s_cur_view < o->nview ? s_cur_view : -1;
    for (int i = 0; i < o->ndash; i++) snprintf(o->dash[i], sizeof(o->dash[i]), "%s", s_dashes[i].title);
    for (int i = 0; i < o->nview; i++) snprintf(o->view[i], sizeof(o->view[i]), "%s", s_views[i].title);
    o->npages = PAGE_COUNT;
    o->page = s_page;
    o->notify[0] = 0;
    if (s_notify && s_notify_lbl && !lv_obj_has_flag(s_notify, LV_OBJ_FLAG_HIDDEN))
        snprintf(o->notify, sizeof(o->notify), "%s", lv_label_get_text(s_notify_lbl));
    lvgl_port_unlock();
}
