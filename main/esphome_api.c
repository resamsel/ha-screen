/* ESPHome native API, plaintext (issue #77): diagnostics as sensors (step 1),
 * board settings as switch / number entities HA can change (step 2).
 *
 * Home Assistant finds the board through mDNS (_esphomelib._tcp), connects to
 * TCP 6053 and talks protobuf messages framed as
 *     0x00 | varint(payload length) | varint(message type) | payload
 * Only the messages a sensor-only device needs are handled; the protobuf fields
 * are written by hand following esphome/components/api/api.proto.
 * One client at a time (Home Assistant keeps one connection); a new connection
 * replaces the old one. The REST diagnostics in ha_client.c stay as they are. */
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_app_desc.h"
#include "mdns.h"
#include "cJSON.h"
#include "freertos/semphr.h"
#include "mbedtls/platform_util.h"
#include "bsp_board.h"
#if BSP_HAS_BATTERY
#include "bsp_battery.h"
#endif
#if BSP_HAS_SHTC3
#include "bsp_shtc3.h"
#endif
#include "ha_client.h"
#include "esphome_api.h"
#include "esphome_noise.h"
#include "provision.h"

#ifndef BSP_EPAPER
#define BSP_EPAPER 0
#endif
#ifndef BSP_HAS_IMU
#define BSP_HAS_IMU 0
#endif

#define TAG "esphome_api"
#define API_PORT 6053
#define STATE_PUSH_MS 30000
#define API_VERSION_MAJOR 1
#define API_VERSION_MINOR 10
#define ESPHOME_COMPAT_VERSION "2025.11.0"   /* what HA reads as the ESPHome version */

enum {
    MSG_HELLO_REQ = 1, MSG_HELLO_RESP = 2, MSG_CONNECT_REQ = 3, MSG_CONNECT_RESP = 4,
    MSG_DISCONNECT_REQ = 5, MSG_DISCONNECT_RESP = 6, MSG_PING_REQ = 7, MSG_PING_RESP = 8,
    MSG_DEVICE_INFO_REQ = 9, MSG_DEVICE_INFO_RESP = 10, MSG_LIST_REQ = 11,
    MSG_LIST_BINARY_SENSOR = 12, MSG_LIST_SENSOR = 16, MSG_LIST_TEXT_SENSOR = 18,
    MSG_LIST_DONE = 19, MSG_SUBSCRIBE_STATES = 20, MSG_BINARY_SENSOR_STATE = 21,
    MSG_SENSOR_STATE = 25, MSG_TEXT_SENSOR_STATE = 27,
    MSG_LIST_SWITCH = 17, MSG_SWITCH_STATE = 26, MSG_SWITCH_CMD = 33,
    MSG_LIST_NUMBER = 49, MSG_NUMBER_STATE = 50, MSG_NUMBER_CMD = 51,
    MSG_LIST_SELECT = 52, MSG_SELECT_STATE = 53, MSG_SELECT_CMD = 54,
    MSG_LIST_TEXT = 97, MSG_TEXT_STATE = 98, MSG_TEXT_CMD = 99,
    MSG_LIST_UPDATE = 116, MSG_UPDATE_STATE = 117, MSG_UPDATE_CMD = 118,
    MSG_SUBSCRIBE_HA_STATES = 38, MSG_SUBSCRIBE_HA_STATE = 39, MSG_HA_STATE = 40,
};
enum { ENT_SENSOR, ENT_BINARY, ENT_TEXT, ENT_SWITCH, ENT_NUMBER, ENT_SELECT, ENT_TEXT_IN };
enum { NM_BOX = 1, NM_SLIDER = 2 };
enum { SC_NONE = 0, SC_MEASUREMENT = 1, SC_TOTAL_INCREASING = 2 };
#define CATEGORY_CONFIG 1
#define CATEGORY_DIAGNOSTIC 2

typedef struct {
    uint32_t key;
    uint8_t kind;
    const char *object_id, *name, *unit, *device_class;
    uint8_t state_class;
    int8_t decimals;
    int8_t setting;          /* switch / number: esphome_setting_t */
    float min, max, step;    /* number */
    uint8_t mode;            /* number: NM_* */
    const char *icon;
} entity_t;

#define K_UPDATE 90
enum { UPDATE_CMD_UPDATE = 1, UPDATE_CMD_CHECK = 2 };
enum { K_RSSI = 1, K_HEAP, K_UPTIME, K_FIRMWARE, K_BATTERY, K_USB, K_TEMP, K_HUMIDITY };
#define K_SETTING(s) (100 + (s))   /* setting entities: key = 100 + esphome_setting_t */
#define SW(s, id, nm, ic) {K_SETTING(s), ENT_SWITCH, id, nm, NULL, NULL, SC_NONE, 0, s, 0, 0, 0, 0, ic}
#define SEL(s, id, nm, ic) {K_SETTING(s), ENT_SELECT, id, nm, NULL, NULL, SC_NONE, 0, s, 0, 0, 0, 0, ic}
#define TXT(s, id, nm, ic) {K_SETTING(s), ENT_TEXT_IN, id, nm, NULL, NULL, SC_NONE, 0, s, 0, 255, 0, 0, ic}
#define NUM(s, id, nm, unit, lo, hi, st, md, ic) {K_SETTING(s), ENT_NUMBER, id, nm, unit, NULL, SC_NONE, 0, s, lo, hi, st, md, ic}

static const entity_t s_ents[] = {
    {K_RSSI, ENT_SENSOR, "wifi_signal", "Wi-Fi signal", "dBm", "signal_strength", SC_MEASUREMENT, 0},
    {K_HEAP, ENT_SENSOR, "free_heap", "Free heap", "B", "data_size", SC_MEASUREMENT, 0},
    {K_UPTIME, ENT_SENSOR, "uptime", "Uptime", "s", "duration", SC_TOTAL_INCREASING, 0},
    {K_FIRMWARE, ENT_TEXT, "firmware", "Firmware", NULL, NULL, SC_NONE, 0},
#if BSP_HAS_BATTERY
    {K_BATTERY, ENT_SENSOR, "battery", "Battery", "%", "battery", SC_MEASUREMENT, 0},
    {K_USB, ENT_BINARY, "usb", "USB", NULL, "plug", SC_NONE, 0},
#endif
#if !BSP_EPAPER
    SW(ES_DARK, "dark_theme", "Dark theme", "mdi:theme-light-dark"),
#endif
    SW(ES_LANDSCAPE, "landscape", "Landscape", "mdi:phone-rotate-landscape"),
    SW(ES_PRES, "presentation", "Presentation", "mdi:presentation-play"),
    NUM(ES_PRES_SECS, "presentation_interval", "Presentation interval", "s", 1, 600, 1, NM_BOX, "mdi:timer-outline"),
#if !BSP_EPAPER   /* no backlight: brightness and night mode change nothing */
    NUM(ES_BRIGHTNESS, "brightness", "Brightness", "%", 5, 100, 1, NM_SLIDER, "mdi:brightness-6"),
    SW(ES_NIGHT, "night", "Night mode", "mdi:weather-night"),
    NUM(ES_NIGHT_BRI, "night_brightness", "Night brightness", "%", 0, 100, 1, NM_SLIDER, "mdi:brightness-4"),
#endif
    NUM(ES_SCR_TO, "screen_timeout", "Screen timeout", "s", 0, 3600, 5, NM_BOX, "mdi:timer-off-outline"),
    SW(ES_SAVER, "screensaver", "Clock screensaver", "mdi:clock-outline"),
    SEL(ES_DASH, "dashboard", "Dashboard", "mdi:view-dashboard"),
    SEL(ES_VIEW, "view", "View", "mdi:view-carousel"),
    NUM(ES_PAGE, "page", "Page", NULL, 1, 1, 1, NM_BOX, "mdi:book-open-page-variant"),   /* max: the pages */
    TXT(ES_NOTIFY, "notification", "Notification", "mdi:message-alert"),
#if BSP_HAS_IMU
    SW(ES_AUTOROT, "auto_rotate", "Auto-rotate", "mdi:screen-rotation"),
    SW(ES_MOTION, "motion_wake", "Wake on pick-up", "mdi:gesture-tap-hold"),
#endif
#if BSP_HAS_SHTC3
    {K_TEMP, ENT_SENSOR, "temperature", "Temperature", "°C", "temperature", SC_MEASUREMENT, 1},
    {K_HUMIDITY, ENT_SENSOR, "humidity", "Humidity", "%", "humidity", SC_MEASUREMENT, 0},
#endif
};
#define ENT_COUNT (sizeof(s_ents) / sizeof(s_ents[0]))

/* ---- protobuf writer ---- */
typedef struct { uint8_t buf[640]; size_t len; } pb_t;

static void pb_varint(pb_t *p, uint32_t v)
{
    do {
        uint8_t b = v & 0x7f;
        v >>= 7;
        if (v) b |= 0x80;
        if (p->len < sizeof(p->buf)) p->buf[p->len++] = b;
    } while (v);
}
static void pb_tag(pb_t *p, uint32_t field, uint32_t wire) { pb_varint(p, field << 3 | wire); }
static void pb_u32(pb_t *p, uint32_t field, uint32_t v) { if (v) { pb_tag(p, field, 0); pb_varint(p, v); } }
static void pb_i32(pb_t *p, uint32_t field, int32_t v)
{
    if (!v) return;
    pb_tag(p, field, 0);
    if (v > 0) { pb_varint(p, (uint32_t)v); return; }
    /* negative int32: sign-extended to 10 bytes */
    uint64_t u = (uint64_t)(int64_t)v;
    while (u >= 0x80) { if (p->len < sizeof(p->buf)) p->buf[p->len++] = (u & 0x7f) | 0x80; u >>= 7; }
    if (p->len < sizeof(p->buf)) p->buf[p->len++] = (uint8_t)u;
}
static void pb_bool(pb_t *p, uint32_t field, bool v) { pb_u32(p, field, v ? 1 : 0); }
static void pb_fixed32(pb_t *p, uint32_t field, uint32_t v)
{
    pb_tag(p, field, 5);
    if (p->len + 4 > sizeof(p->buf)) return;
    for (int i = 0; i < 4; i++) p->buf[p->len++] = (v >> (8 * i)) & 0xff;
}
static void pb_float(pb_t *p, uint32_t field, float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    pb_fixed32(p, field, u);
}
static void pb_str(pb_t *p, uint32_t field, const char *s)
{
    if (!s || !*s) return;
    size_t n = strlen(s);
    pb_tag(p, field, 2);
    pb_varint(p, n);
    if (p->len + n > sizeof(p->buf)) return;
    memcpy(p->buf + p->len, s, n);
    p->len += n;
}

/* ---- device identity ---- */
static char s_host[32];        /* API / mDNS name: the board name with '-' for '_' */
static char s_mac_txt[13];     /* a1b2c3d4e5f6 */
static char s_mac_str[18];     /* A1:B2:C3:D4:E5:F6 */

static void make_host(char *out, size_t n)
{
    snprintf(out, n, "%s", ha_client_board_name());
    for (char *c = out; *c; c++) if (*c == '_') *c = '-';
}

/* ---- the board's lists and states ---- */
static esphome_board_cb_t s_board_cb;
void esphome_api_set_board_cb(esphome_board_cb_t cb) { s_board_cb = cb; }
static esphome_board_t s_board;      /* last read (API task only) */
static uint32_t s_listed_hash;       /* of the options the client was given */
static bool s_listed;

static void board_read(void)
{
    memset(&s_board, 0, sizeof(s_board));
    s_board.cur_dash = s_board.cur_view = -1;
    if (s_board_cb) s_board_cb(&s_board);
    if (s_board.ndash > ESPHOME_MAX_OPTIONS) s_board.ndash = ESPHOME_MAX_OPTIONS;
    if (s_board.nview > ESPHOME_MAX_OPTIONS) s_board.nview = ESPHOME_MAX_OPTIONS;
}

/* What ListEntities depends on: the options and the page count */
static uint32_t board_hash(void)
{
    uint32_t h = 2166136261u;
    #define MIX(p, n) for (size_t _i = 0; _i < (n); _i++) h = (h ^ ((const uint8_t *)(p))[_i]) * 16777619u
    MIX(&s_board.ndash, sizeof(int)); MIX(&s_board.nview, sizeof(int)); MIX(&s_board.npages, sizeof(int));
    MIX(s_board.dash, s_board.ndash * sizeof(s_board.dash[0]));
    MIX(s_board.view, s_board.nview * sizeof(s_board.view[0]));
    #undef MIX
    return h;
}

/* ---- connection ---- */
static int s_client = -1;
static bool s_subscribed;

/* Noise (step 3): with a key from the setup portal every client must encrypt */
#define NOISE_NAME "Noise_NNpsk0_25519_ChaChaPoly_SHA256"
static uint8_t s_psk[NOISE_KEY_LEN];
static bool s_noise;                     /* a key is set */
enum { CS_HELLO, CS_HANDSHAKE, CS_DATA };
static int s_cstate;                     /* this connection's Noise state */
static noise_cipher_t s_tx, s_rx;
static uint8_t s_prologue[12 + 2 + 64];
static size_t s_prologue_len;
static uint8_t s_nbuf[4 + 1024 + NOISE_TAG_LEN];   /* one Noise frame (in or out) */

static bool send_all(const uint8_t *d, size_t n)
{
    while (n) {
        int w = send(s_client, d, n, 0);
        if (w <= 0) return false;
        d += w;
        n -= w;
    }
    return true;
}

/* A Noise frame: 0x01, length (big-endian 16 bit), payload */
static bool send_noise_frame(const uint8_t *d, size_t n)
{
    uint8_t h[3] = {0x01, (uint8_t)(n >> 8), (uint8_t)n};
    return send_all(h, 3) && (!n || send_all(d, n));
}

/* Handshake failure with its reason (ESPHome's wire contract: 0x01, then the text) */
static void send_reject(const char *why)
{
    uint8_t b[40];
    size_t n = strlen(why);
    if (n > sizeof(b) - 1) n = sizeof(b) - 1;
    b[0] = 0x01;
    memcpy(b + 1, why, n);
    send_noise_frame(b, n + 1);
    ESP_LOGW(TAG, "handshake rejected: %s", why);
}

static bool send_msg(uint32_t type, const pb_t *body)
{
    size_t blen = body ? body->len : 0;
    if (s_noise) {        /* encrypted: type and length (16 bit each) before the payload */
        if (s_cstate != CS_DATA || 4 + blen + NOISE_TAG_LEN > sizeof(s_nbuf)) return false;
        uint8_t *m = s_nbuf;
        m[0] = type >> 8; m[1] = type; m[2] = blen >> 8; m[3] = blen;
        if (blen) memcpy(m + 4, body->buf, blen);
        if (!noise_encrypt(&s_tx, m, 4 + blen, m)) return false;
        return send_noise_frame(m, 4 + blen + NOISE_TAG_LEN);
    }
    pb_t hdr = {.len = 0};
    hdr.buf[hdr.len++] = 0x00;
    pb_varint(&hdr, body ? body->len : 0);
    pb_varint(&hdr, type);
    if (!send_all(hdr.buf, hdr.len)) return false;
    return !body || !body->len || send_all(body->buf, body->len);
}

static bool recv_all(uint8_t *d, size_t n)
{
    while (n) {
        int r = recv(s_client, d, n, 0);
        if (r <= 0) return false;
        d += r;
        n -= r;
    }
    return true;
}

static bool recv_varint(uint32_t *v)
{
    *v = 0;
    for (int shift = 0; shift < 35; shift += 7) {
        uint8_t b;
        if (!recv_all(&b, 1)) return false;
        *v |= (uint32_t)(b & 0x7f) << shift;
        if (!(b & 0x80)) return true;
    }
    return false;
}

/* ---- messages ---- */
static bool send_hello(void)
{
    pb_t p = {.len = 0};
    pb_u32(&p, 1, API_VERSION_MAJOR);
    pb_u32(&p, 2, API_VERSION_MINOR);
    pb_str(&p, 3, "ha-screen " BSP_BOARD_NAME);
    pb_str(&p, 4, s_host);
    return send_msg(MSG_HELLO_RESP, &p);
}

/* HA's ESPHome integration takes manufacturer and model from project_name ("maker.model") */
#define PROJECT_NAME BSP_MANUFACTURER "." BSP_MODEL

static bool send_device_info(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    char built[40];
    snprintf(built, sizeof(built), "%.15s, %.15s", app->date, app->time);
    pb_t p = {.len = 0};
    pb_str(&p, 2, s_host);
    pb_str(&p, 3, s_mac_str);
    pb_str(&p, 4, ESPHOME_COMPAT_VERSION);
    pb_str(&p, 5, built);
    pb_str(&p, 6, BSP_MODEL);
    pb_str(&p, 8, PROJECT_NAME);               /* HA: manufacturer.model, and the version with it */
    pb_str(&p, 9, app->version);
    pb_str(&p, 12, BSP_MANUFACTURER);
    pb_str(&p, 13, ha_client_board_name());
    pb_bool(&p, 19, s_noise);                  /* api_encryption_supported */
    return send_msg(MSG_DEVICE_INFO_RESP, &p);
}

/* ---- firmware update entity ---- */
static esphome_update_cb_t s_upd_read;
static esphome_update_cmd_cb_t s_upd_cmd;
void esphome_api_set_update_cb(esphome_update_cb_t read, esphome_update_cmd_cb_t cmd) { s_upd_read = read; s_upd_cmd = cmd; }
static esphome_update_t s_upd_sent;
static bool s_upd_has;

/* Send the update state when it changed (always when force) */
static bool send_update(bool force)
{
    if (!s_upd_read) return true;
    esphome_update_t u;
    memset(&u, 0, sizeof u);   /* padding too: compared with memcmp */
    u.pct = -1;
    s_upd_read(&u);
    if (!force && s_upd_has && !memcmp(&u, &s_upd_sent, sizeof u)) return true;
    pb_t p = {.len = 0};
    pb_fixed32(&p, 1, K_UPDATE);
    pb_bool(&p, 3, u.in_progress);
    pb_bool(&p, 4, u.in_progress && u.pct >= 0);
    if (u.in_progress && u.pct >= 0) pb_float(&p, 5, (float)u.pct);
    pb_str(&p, 6, u.current);
    pb_str(&p, 7, u.latest[0] ? u.latest : u.current);
    pb_str(&p, 8, "ha-screen");
    pb_str(&p, 9, u.summary);
    if (u.latest[0]) {
        char url[96];
        snprintf(url, sizeof url, "https://github.com/resamsel/ha-screen/releases/tag/%s", u.latest);
        pb_str(&p, 10, url);
    }
    if (!send_msg(MSG_UPDATE_STATE, &p)) return false;
    s_upd_sent = u;
    s_upd_has = true;
    return true;
}

static bool send_list(void)
{
    board_read();
    s_listed_hash = board_hash();
    s_listed = true;
    for (size_t i = 0; i < ENT_COUNT; i++) {
        const entity_t *e = &s_ents[i];
        pb_t p = {.len = 0};
        pb_str(&p, 1, e->object_id);
        pb_fixed32(&p, 2, e->key);
        pb_str(&p, 3, e->name);
        uint32_t type;
        switch (e->kind) {
        case ENT_SENSOR:
            pb_str(&p, 6, e->unit);
            pb_i32(&p, 7, e->decimals);
            pb_str(&p, 9, e->device_class);
            pb_u32(&p, 10, e->state_class);
            pb_u32(&p, 13, CATEGORY_DIAGNOSTIC);
            type = MSG_LIST_SENSOR;
            break;
        case ENT_BINARY:
            pb_str(&p, 5, e->device_class);
            pb_u32(&p, 9, CATEGORY_DIAGNOSTIC);
            type = MSG_LIST_BINARY_SENSOR;
            break;
        case ENT_SWITCH:
            pb_str(&p, 5, e->icon);
            pb_u32(&p, 8, CATEGORY_CONFIG);
            type = MSG_LIST_SWITCH;
            break;
        case ENT_SELECT: {
            pb_str(&p, 5, e->icon);
            int n = e->setting == ES_DASH ? s_board.ndash : s_board.nview;
            for (int k = 0; k < n; k++)
                pb_str(&p, 6, e->setting == ES_DASH ? s_board.dash[k] : s_board.view[k]);
            pb_u32(&p, 8, CATEGORY_CONFIG);
            type = MSG_LIST_SELECT;
            break;
        }
        case ENT_TEXT_IN:
            pb_str(&p, 5, e->icon);
            pb_u32(&p, 9, (uint32_t)e->max);
            type = MSG_LIST_TEXT;
            break;
        case ENT_NUMBER:
            pb_str(&p, 5, e->icon);
            pb_float(&p, 6, e->min);
            pb_float(&p, 7, e->setting == ES_PAGE ? (s_board.npages > 1 ? s_board.npages : 1) : e->max);
            pb_float(&p, 8, e->step);
            pb_u32(&p, 10, CATEGORY_CONFIG);
            pb_str(&p, 11, e->unit);
            pb_u32(&p, 12, e->mode);
            type = MSG_LIST_NUMBER;
            break;
        default:
            pb_u32(&p, 7, CATEGORY_DIAGNOSTIC);
            type = MSG_LIST_TEXT_SENSOR;
            break;
        }
        if (!send_msg(type, &p)) return false;
    }
    if (s_upd_read) {      /* the firmware update entity */
        pb_t p = {.len = 0};
        pb_str(&p, 1, "firmware_update");
        pb_fixed32(&p, 2, K_UPDATE);
        pb_str(&p, 3, "Firmware");
        pb_u32(&p, 7, CATEGORY_CONFIG);
        pb_str(&p, 8, "firmware");
        if (!send_msg(MSG_LIST_UPDATE, &p)) return false;
    }
    return send_msg(MSG_LIST_DONE, NULL);
}

static bool send_sensor(uint32_t key, bool have, float v)
{
    pb_t p = {.len = 0};
    pb_fixed32(&p, 1, key);
    if (have) pb_float(&p, 2, v);
    pb_bool(&p, 3, !have);
    return send_msg(MSG_SENSOR_STATE, &p);
}

static bool send_states(void)
{
    bool ok = true;
    wifi_ap_record_t ap;
    bool rssi = esp_wifi_sta_get_ap_info(&ap) == ESP_OK;
    ok &= send_sensor(K_RSSI, rssi, rssi ? ap.rssi : 0);
    ok &= send_sensor(K_HEAP, true, (float)heap_caps_get_free_size(MALLOC_CAP_8BIT));
    ok &= send_sensor(K_UPTIME, true, (float)(esp_timer_get_time() / 1000000));
    {
        pb_t p = {.len = 0};
        pb_fixed32(&p, 1, K_FIRMWARE);
        pb_str(&p, 2, esp_app_get_description()->version);
        ok &= send_msg(MSG_TEXT_SENSOR_STATE, &p);
    }
#if BSP_HAS_BATTERY
    float volts;
    int pct;
    bool bat = bsp_battery_read(&volts, &pct);
    ok &= send_sensor(K_BATTERY, bat, bat ? pct : 0);
    {
        pb_t p = {.len = 0};
        pb_fixed32(&p, 1, K_USB);
        pb_bool(&p, 2, bsp_usb_connected());
        ok &= send_msg(MSG_BINARY_SENSOR_STATE, &p);
    }
#endif
#if BSP_HAS_SHTC3
    float tc, rh;
    bool sht = bsp_shtc3_read(&tc, &rh);
    ok &= send_sensor(K_TEMP, sht, tc);
    ok &= send_sensor(K_HUMIDITY, sht, rh);
#endif
    return ok;
}

/* ---- settings ---- */
static esphome_cmd_cb_t s_cmd_cb;
void esphome_api_set_cmd_cb(esphome_cmd_cb_t cb) { s_cmd_cb = cb; }

static float s_sent[ES_COUNT];   /* last value sent per setting */
static char s_sent_notify[256];
static bool s_sent_has;

static void settings_read(float v[ES_COUNT])
{
    ha_local_t L = {0};
    ha_client_get_local(&L);
    v[ES_DARK] = L.dark;
    v[ES_LANDSCAPE] = L.landscape;
    v[ES_PRES] = L.pres_on;
    v[ES_PRES_SECS] = L.pres_secs;
    v[ES_BRIGHTNESS] = L.bri_pct;
    v[ES_NIGHT] = L.night;
    v[ES_NIGHT_BRI] = L.night_pct;
    v[ES_SCR_TO] = L.timeout_s;
    v[ES_AUTOROT] = L.auto_rot;
    v[ES_MOTION] = L.motion;
    v[ES_SAVER] = L.saver;
    board_read();
    v[ES_PAGE] = s_board.page + 1;
    v[ES_DASH] = s_board.cur_dash;
    v[ES_VIEW] = s_board.cur_view;
    v[ES_NOTIFY] = 0;   /* compared as text */
}

/* Send the settings that changed since the last call (all of them when force) */
static bool send_settings(bool force)
{
    float v[ES_COUNT];
    settings_read(v);
    for (size_t i = 0; i < ENT_COUNT; i++) {
        const entity_t *e = &s_ents[i];
        if (e->kind != ENT_SWITCH && e->kind != ENT_NUMBER && e->kind != ENT_SELECT && e->kind != ENT_TEXT_IN) continue;
        if (e->kind == ENT_TEXT_IN) {
            if (!force && s_sent_has && !strcmp(s_board.notify, s_sent_notify)) continue;
        } else if (!force && s_sent_has && v[e->setting] == s_sent[e->setting]) continue;
        pb_t p = {.len = 0};
        pb_fixed32(&p, 1, e->key);
        if (e->kind == ENT_TEXT_IN) {
            pb_str(&p, 2, s_board.notify);
            if (!send_msg(MSG_TEXT_STATE, &p)) return false;
        } else if (e->kind == ENT_SELECT) {
            int cur = (int)v[e->setting];
            const char *opt = cur < 0 ? NULL : e->setting == ES_DASH ? s_board.dash[cur] : s_board.view[cur];
            pb_str(&p, 2, opt);
            pb_bool(&p, 3, opt == NULL);
            if (!send_msg(MSG_SELECT_STATE, &p)) return false;
        } else if (e->kind == ENT_SWITCH) {
            pb_bool(&p, 2, v[e->setting] != 0);
            if (!send_msg(MSG_SWITCH_STATE, &p)) return false;
        } else {
            pb_float(&p, 2, v[e->setting]);
            if (!send_msg(MSG_NUMBER_STATE, &p)) return false;
        }
    }
    memcpy(s_sent, v, sizeof(s_sent));
    snprintf(s_sent_notify, sizeof(s_sent_notify), "%s", s_board.notify);
    s_sent_has = true;
    return true;
}

/* A switch or number command: fields 1 = key (fixed32), 2 = state (bool varint or float) */
static void command(uint32_t type, const uint8_t *d, size_t n)
{
    uint32_t key = 0;
    float val = 0;
    bool have_key = false;
    char text[256] = "";
    size_t i = 0;
    while (i < n) {
        uint32_t tag = 0;
        for (int sh = 0; i < n; sh += 7) { uint8_t b = d[i++]; tag |= (uint32_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
        uint32_t field = tag >> 3, wire = tag & 7;
        if (wire == 5 && i + 4 <= n) {
            uint32_t u = d[i] | d[i + 1] << 8 | d[i + 2] << 16 | (uint32_t)d[i + 3] << 24;
            i += 4;
            if (field == 1) { key = u; have_key = true; }
            else if (field == 2) memcpy(&val, &u, 4);
        } else if (wire == 0) {
            uint32_t u = 0;
            for (int sh = 0; i < n; sh += 7) { uint8_t b = d[i++]; u |= (uint32_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
            if (field == 2) val = u ? 1 : 0;
        } else if (wire == 2) {
            uint32_t len = 0;
            for (int sh = 0; i < n; sh += 7) { uint8_t b = d[i++]; len |= (uint32_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
            if (len > n - i) return;
            if (field == 2) { size_t c = len < sizeof(text) - 1 ? len : sizeof(text) - 1; memcpy(text, d + i, c); text[c] = 0; }
            i += len;
        } else {
            return;   /* nothing else in these messages */
        }
    }
    for (size_t k = 0; have_key && k < ENT_COUNT; k++) {
        const entity_t *e = &s_ents[k];
        if (e->key != key) continue;
        uint8_t want = type == MSG_SWITCH_CMD ? ENT_SWITCH : type == MSG_NUMBER_CMD ? ENT_NUMBER :
                       type == MSG_SELECT_CMD ? ENT_SELECT : ENT_TEXT_IN;
        if (e->kind != want) return;
        if (e->kind == ENT_NUMBER && val < e->min) val = e->min;
        if (e->kind == ENT_NUMBER && e->setting != ES_PAGE && val > e->max) val = e->max;
        if (e->kind == ENT_SELECT) {     /* the option's index, from the lists the client was given */
            board_read();
            int n = e->setting == ES_DASH ? s_board.ndash : s_board.nview;
            val = -1;
            for (int k = 0; k < n && val < 0; k++)
                if (!strcmp(text, e->setting == ES_DASH ? s_board.dash[k] : s_board.view[k])) val = k;
            if (val < 0) { ESP_LOGW(TAG, "%s: no option '%s'", e->object_id, text); return; }
        }
        ESP_LOGI(TAG, "command %s = %g '%s'", e->object_id, val, text);
        if (s_cmd_cb) s_cmd_cb((esphome_setting_t)e->setting, val, text);
        return;
    }
}

/* ---- HA states (step 4) ---- */
static SemaphoreHandle_t s_ha_lock;
static char (*s_ha_ids)[64];          /* the entities the HA task wants (heap) */
static int s_ha_n;
static uint32_t s_ha_hash;            /* of that list */
static volatile bool s_ha_sub;        /* HA subscribed to the list with hash s_ha_sent_hash */
static uint32_t s_ha_sent_hash;
static bool s_ha_asked;               /* this client asked for HA states (maybe before the list existed) */
static esphome_ha_state_cb_t s_ha_state_cb;
static esphome_ha_live_cb_t s_ha_live_cb;
static cJSON *s_ha_pend;              /* states not yet handed over: {"event":{"c":{id:{"+":...}}}} */
static int s_ha_pend_n;
static int64_t s_ha_pend_at;

void esphome_api_set_ha_state_cb(esphome_ha_state_cb_t states, esphome_ha_live_cb_t live)
{
    s_ha_state_cb = states;
    s_ha_live_cb = live;
}

bool esphome_api_ha_live(void) { return s_ha_sub; }

void esphome_api_set_ha_entities(const char *const *ids, int n)
{
    if (!s_ha_lock) return;               /* not started */
    uint32_t h = 2166136261u;
    for (int k = 0; k < n; k++)
        for (const char *c = ids[k]; ; c++) { h = (h ^ (uint8_t)*c) * 16777619u; if (!*c) break; }
    xSemaphoreTake(s_ha_lock, portMAX_DELAY);
    if (h != s_ha_hash || n != s_ha_n) {
        char (*a)[64] = n ? malloc(n * sizeof(*a)) : NULL;
        if (n && !a) { xSemaphoreGive(s_ha_lock); return; }
        for (int k = 0; k < n; k++) snprintf(a[k], sizeof(a[k]), "%s", ids[k]);
        free(s_ha_ids);
        s_ha_ids = a;
        s_ha_n = n;
        s_ha_hash = h;
    }
    xSemaphoreGive(s_ha_lock);
}

static void ha_live_set(bool on)
{
    if (s_ha_sub == on) return;
    s_ha_sub = on;
    ESP_LOGI(TAG, "HA states %s", on ? "subscribed" : "ended");
    if (s_ha_live_cb) s_ha_live_cb();
}

/* The attributes the display reads (live.c), per domain; the state always */
static const char *const *domain_attrs(const char *id)
{
    static const char *const any[] = {"friendly_name", "unit_of_measurement", "icon", NULL};
    static const char *const weather[] = {"friendly_name", "temperature", "humidity", "temperature_unit", NULL};
    static const char *const number[] = {"friendly_name", "unit_of_measurement", "min", "max", NULL};
    static const char *const climate[] = {"friendly_name", "current_temperature", "temperature", "min_temp", "max_temp",
                                          "target_temp_step", "hvac_action", NULL};
    static const char *const media[] = {"friendly_name", "media_title", "media_artist", NULL};
    static const char *const light[] = {"friendly_name", "brightness", NULL};
    static const char *const helper[] = {NULL};   /* the board's own helpers: the state is enough */
    if (!strncmp(id, "weather.", 8)) return weather;
    if (!strncmp(id, "input_number.", 13)) return number;
    if (!strncmp(id, "climate.", 8)) return climate;
    if (!strncmp(id, "media_player.", 13)) return media;
    if (!strncmp(id, "light.", 6)) return light;
    if (!strncmp(id, "input_text.", 11) || !strncmp(id, "input_boolean.", 14)) return helper;
    return any;
}

static bool send_ha_sub(const char *id, const char *attr)
{
    pb_t p = {.len = 0};
    pb_str(&p, 1, id);
    pb_str(&p, 2, attr);
    return send_msg(MSG_SUBSCRIBE_HA_STATE, &p);
}

/* HA asked which states we want: every entity's state and its domain's attributes */
static bool ha_subscribe(void)
{
    bool ok = true;
    int n = 0;
    xSemaphoreTake(s_ha_lock, portMAX_DELAY);
    for (int k = 0; ok && k < s_ha_n; k++) {
        ok &= send_ha_sub(s_ha_ids[k], NULL);
        for (const char *const *a = domain_attrs(s_ha_ids[k]); ok && *a; a++) ok &= send_ha_sub(s_ha_ids[k], *a);
        n++;
    }
    s_ha_sent_hash = s_ha_hash;
    s_ha_asked = true;
    xSemaphoreGive(s_ha_lock);
    ESP_LOGI(TAG, "asked HA for %d entities' states", n);
    ha_live_set(ok && n > 0);
    return ok;
}

static void ha_flush(void)
{
    if (!s_ha_pend) return;
    char *json = cJSON_PrintUnformatted(s_ha_pend);
    cJSON_Delete(s_ha_pend);
    s_ha_pend = NULL;
    s_ha_pend_n = 0;
    if (json && s_ha_state_cb) s_ha_state_cb(json);   /* the callee frees it */
    else free(json);
}

/* HomeAssistantStateResponse: entity_id = 1, state = 2, attribute = 3 */
static void ha_state(const uint8_t *d, size_t n)
{
    char f[4][256] = {"", "", "", ""};
    for (size_t i = 0; i < n; ) {
        uint32_t tag = 0, len = 0;
        for (int sh = 0; i < n; sh += 7) { uint8_t b = d[i++]; tag |= (uint32_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
        if ((tag & 7) != 2) return;
        for (int sh = 0; i < n; sh += 7) { uint8_t b = d[i++]; len |= (uint32_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
        if (len > n - i) return;
        uint32_t fld = tag >> 3;
        if (fld >= 1 && fld <= 3) { size_t c = len < 255 ? len : 255; memcpy(f[fld], d + i, c); f[fld][c] = 0; }
        i += len;
    }
    if (!f[1][0]) return;
    if (!s_ha_pend) {
        s_ha_pend = cJSON_CreateObject();
        cJSON *ev = cJSON_AddObjectToObject(s_ha_pend, "event");
        if (!ev || !cJSON_AddObjectToObject(ev, "c")) { cJSON_Delete(s_ha_pend); s_ha_pend = NULL; return; }
        s_ha_pend_at = esp_timer_get_time() / 1000;
    }
    cJSON *c = cJSON_GetObjectItem(cJSON_GetObjectItem(s_ha_pend, "event"), "c");
    cJSON *e = cJSON_GetObjectItemCaseSensitive(c, f[1]);
    if (!e) e = cJSON_AddObjectToObject(c, f[1]);
    cJSON *plus = e ? cJSON_GetObjectItem(e, "+") : NULL;
    if (e && !plus) plus = cJSON_AddObjectToObject(e, "+");
    if (!plus) return;
    if (!f[3][0]) {
        cJSON_DeleteItemFromObject(plus, "s");
        cJSON_AddStringToObject(plus, "s", f[2]);
    } else {
        cJSON *a = cJSON_GetObjectItem(plus, "a");
        if (!a) a = cJSON_AddObjectToObject(plus, "a");
        if (a) { cJSON_DeleteItemFromObjectCaseSensitive(a, f[3]); cJSON_AddStringToObject(a, f[3], f[2]); }
    }
    if (++s_ha_pend_n >= 24) ha_flush();
}

/* Handle one message; false closes the connection */
static bool handle(uint32_t type)
{
    switch (type) {
    case MSG_HELLO_REQ:      return send_hello();
    case MSG_CONNECT_REQ: {  /* no password: never invalid */
        pb_t p = {.len = 0};
        return send_msg(MSG_CONNECT_RESP, &p);
    }
    case MSG_DEVICE_INFO_REQ: return send_device_info();
    case MSG_LIST_REQ:       return send_list();
    case MSG_SUBSCRIBE_STATES:
        s_subscribed = true;
        return send_states() && send_settings(true) && send_update(true);
    case MSG_PING_REQ:       return send_msg(MSG_PING_RESP, NULL);
    case MSG_SUBSCRIBE_HA_STATES: return ha_subscribe();
    case MSG_PING_RESP:      return true;
    case MSG_DISCONNECT_REQ:
        send_msg(MSG_DISCONNECT_RESP, NULL);
        return false;
    case MSG_DISCONNECT_RESP: return false;
    default:
        ESP_LOGD(TAG, "ignored message %u", (unsigned)type);
        return true;   /* subscriptions we don't support (logs, services, ...) */
    }
}

/* A decoded message: commands carry fields we read, the rest only their type */
static bool dispatch(uint32_t type, const uint8_t *body, size_t len)
{
    if (type == MSG_UPDATE_CMD) {     /* 1 = key (fixed32), 2 = command */
        uint32_t key = 0, cmd = 0;
        for (size_t i = 0; i < len;) {
            uint8_t tag = body[i++];
            if (tag == (1 << 3 | 5) && i + 4 <= len) { key = body[i] | body[i + 1] << 8 | body[i + 2] << 16 | (uint32_t)body[i + 3] << 24; i += 4; }
            else if ((tag & 7) == 0) {
                uint32_t u = 0;
                for (int sh = 0; i < len; sh += 7) { uint8_t b = body[i++]; u |= (uint32_t)(b & 0x7f) << sh; if (!(b & 0x80)) break; }
                if (tag >> 3 == 2) cmd = u;
            } else break;
        }
        ESP_LOGI(TAG, "update command %u", (unsigned)cmd);
        if (key == K_UPDATE && s_upd_cmd && (cmd == UPDATE_CMD_UPDATE || cmd == UPDATE_CMD_CHECK)) s_upd_cmd(cmd == UPDATE_CMD_UPDATE);
        return true;
    }
    if (type == MSG_SWITCH_CMD || type == MSG_NUMBER_CMD || type == MSG_SELECT_CMD || type == MSG_TEXT_CMD) {
        command(type, body, len);
        return true;     /* the new state follows from the settings poll */
    }
    if (type == MSG_HA_STATE) { ha_state(body, len); return true; }
    return handle(type);
}

/* Plaintext frame after its 0x00 preamble */
static bool read_plain(void)
{
    uint32_t len, type;
    if (!recv_varint(&len) || !recv_varint(&type)) return false;
    uint8_t body[600];   /* a notification text, or an HA state (id, state up to 255, attribute) */
    size_t got = 0;
    while (len) {
        uint8_t skip[64];
        size_t n = len < sizeof(skip) ? len : sizeof(skip);
        if (!recv_all(skip, n)) return false;
        if (got + n <= sizeof(body)) { memcpy(body + got, skip, n); got += n; }
        len -= n;
    }
    return dispatch(type, body, got);
}

/* Noise frame after its 0x01 indicator: handshake steps, then encrypted messages */
static bool read_noise(void)
{
    uint8_t h[2];
    if (!recv_all(h, 2)) return false;
    size_t n = h[0] << 8 | h[1];
    if (n > sizeof(s_nbuf)) { send_reject("Bad handshake packet len"); return false; }
    if (!recv_all(s_nbuf, n)) return false;
    switch (s_cstate) {
    case CS_HELLO: {     /* client hello: its payload joins the prologue; we answer with ours */
        if (n > sizeof(s_prologue) - 14) return false;
        memcpy(s_prologue, "NoiseAPIInit", 12);
        s_prologue[12] = n >> 8;
        s_prologue[13] = n;
        memcpy(s_prologue + 14, s_nbuf, n);
        s_prologue_len = 14 + n;
        uint8_t hello[1 + sizeof(s_host) + sizeof(s_mac_txt)];
        size_t hl = 0, nl = strlen(s_host) + 1, ml = strlen(s_mac_txt) + 1;
        hello[hl++] = 0x01;                    /* chosen protocol: Noise_NNpsk0_25519_ChaChaPoly_SHA256 */
        memcpy(hello + hl, s_host, nl); hl += nl;          /* name, so HA picks the right key */
        memcpy(hello + hl, s_mac_txt, ml); hl += ml;
        s_cstate = CS_HANDSHAKE;
        return send_noise_frame(hello, hl);
    }
    case CS_HANDSHAKE: {
        if (!n || s_nbuf[0] != 0x00) { send_reject("Bad handshake error byte"); return false; }
        if (n - 1 != NOISE_HS_LEN) { send_reject("Bad handshake packet len"); return false; }
        uint8_t reply[1 + NOISE_HS_LEN];
        noise_result_t r = noise_responder_handshake(s_psk, s_prologue, s_prologue_len, s_nbuf + 1, reply + 1, &s_tx, &s_rx);
        if (r == NOISE_MAC_FAILURE) { send_reject("Handshake MAC failure"); return false; }   /* HA: wrong key */
        if (r != NOISE_OK) { send_reject("Handshake error"); return false; }
        reply[0] = 0x00;
        s_cstate = CS_DATA;
        ESP_LOGI(TAG, "encrypted session up");
        return send_noise_frame(reply, sizeof(reply));
    }
    default: {
        if (n < 4 + NOISE_TAG_LEN || !noise_decrypt(&s_rx, s_nbuf, n, s_nbuf)) {
            ESP_LOGW(TAG, "can't decrypt a message");
            return false;
        }
        size_t len = s_nbuf[2] << 8 | s_nbuf[3];
        if (len > n - NOISE_TAG_LEN - 4) return false;
        return dispatch(s_nbuf[0] << 8 | s_nbuf[1], s_nbuf + 4, len);
    }
    }
}

/* Read one frame; false on a closed or broken connection */
static bool read_frame(void)
{
    uint8_t pre;
    if (!recv_all(&pre, 1)) return false;
    if (s_noise) {
        if (pre == 0x01) return read_noise();
        send_reject("Bad indicator byte");      /* a plaintext client: HA then asks for the key */
        return false;
    }
    if (pre == 0x00) return read_plain();
    ESP_LOGW(TAG, "client wants encryption; no key is set in the setup portal");
    return false;
}

static void client_close(void)
{
    if (s_client >= 0) close(s_client);
    s_client = -1;
    s_subscribed = false;
    s_sent_has = false;
    s_listed = false;
    s_cstate = CS_HELLO;
    ha_flush();
    ha_live_set(false);
    s_ha_asked = false;
    mbedtls_platform_zeroize(&s_tx, sizeof(s_tx));
    mbedtls_platform_zeroize(&s_rx, sizeof(s_rx));
}

static void mdns_refresh(void)
{
    char host[32];
    make_host(host, sizeof(host));
    if (!strcmp(host, s_host)) return;
    ESP_LOGI(TAG, "mDNS name %s -> %s", s_host, host);
    snprintf(s_host, sizeof(s_host), "%s", host);
    mdns_hostname_set(s_host);
    mdns_instance_name_set(s_host);
    mdns_service_instance_name_set("_esphomelib", "_tcp", s_host);
}

static void mdns_announce(void)
{
    ESP_ERROR_CHECK_WITHOUT_ABORT(mdns_init());
    mdns_hostname_set(s_host);
    mdns_instance_name_set(s_host);
    const esp_app_desc_t *app = esp_app_get_description();
    mdns_txt_item_t txt[] = {
        {"version", ESPHOME_COMPAT_VERSION},
        {"mac", s_mac_txt},
        {"board", BSP_BOARD_NAME},
        {"platform", CONFIG_IDF_TARGET},
        {"network", "wifi"},
        {"project_name", PROJECT_NAME},
        {"project_version", app->version},
        {"friendly_name", ha_client_board_name()},
        {"api_encryption", NOISE_NAME},         /* last: left out without a key */
    };
    size_t ntxt = sizeof(txt) / sizeof(txt[0]) - (s_noise ? 0 : 1);
    esp_err_t err = mdns_service_add(s_host, "_esphomelib", "_tcp", API_PORT, txt, ntxt);
    ESP_LOGI(TAG, "mDNS %s._esphomelib._tcp: %s", s_host, esp_err_to_name(err));
}

static void api_task(void *arg)
{
    int srv = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    int one = 1;
    setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a = {.sin_family = AF_INET, .sin_port = htons(API_PORT), .sin_addr.s_addr = htonl(INADDR_ANY)};
    if (srv < 0 || bind(srv, (struct sockaddr *)&a, sizeof(a)) || listen(srv, 1)) {
        ESP_LOGE(TAG, "can't listen on %d: errno %d", API_PORT, errno);
        if (srv >= 0) close(srv);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "listening on %d", API_PORT);
    int64_t pushed = 0;
    for (;;) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(srv, &rd);
        int maxfd = srv;
        if (s_client >= 0) { FD_SET(s_client, &rd); if (s_client > maxfd) maxfd = s_client; }
        struct timeval tv = {.tv_sec = s_ha_pend ? 0 : 1, .tv_usec = s_ha_pend ? 100000 : 0};
        int n = select(maxfd + 1, &rd, NULL, NULL, &tv);
        if (n > 0 && FD_ISSET(srv, &rd)) {
            int c = accept(srv, NULL, NULL);
            if (c >= 0) {
                if (s_client >= 0) ESP_LOGI(TAG, "new client replaces the old one");
                client_close();
                s_client = c;
                setsockopt(c, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
                struct timeval to = {.tv_sec = 5};   /* a stalled peer can't block the task */
                setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &to, sizeof(to));
                setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &to, sizeof(to));
                ESP_LOGI(TAG, "client connected");
                mdns_refresh();
                continue;    /* its fd joins the next select */
            }
        }
        if (n > 0 && s_client >= 0 && FD_ISSET(s_client, &rd) && !read_frame()) {
            ESP_LOGI(TAG, "client gone");
            client_close();
        }
        int64_t now = esp_timer_get_time() / 1000;
        if (s_ha_pend && now - s_ha_pend_at >= 100) ha_flush();     /* a burst: hand it over in one go */
        if (s_ha_asked && s_ha_hash != s_ha_sent_hash) {
            ESP_LOGI(TAG, "entities changed: reconnect so HA subscribes to the new list");
            client_close();
        }
        if (s_subscribed && (!send_settings(false) || !send_update(false))) client_close();   /* changes from the board or HA */
        if (s_client >= 0 && s_listed && board_hash() != s_listed_hash) {
            ESP_LOGI(TAG, "dashboards, views or pages changed: reconnect to list them again");
            client_close();              /* HA reconnects and asks for the entities again */
        }
        if (now - pushed >= STATE_PUSH_MS) {
            pushed = now;
            mdns_refresh();
            if (s_subscribed && !send_states()) client_close();
        }
    }
}

#ifndef BSP_API_STACK
#define BSP_API_STACK 8192
#endif
void esphome_api_start(void)
{
    static bool started;
    if (started) return;
    started = true;
    uint8_t mac[6];
    esp_read_mac(mac, ESP_MAC_WIFI_STA);
    snprintf(s_mac_txt, sizeof(s_mac_txt), "%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    snprintf(s_mac_str, sizeof(s_mac_str), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    make_host(s_host, sizeof(s_host));
    s_ha_lock = xSemaphoreCreateMutex();
    s_noise = prov_api_key(s_psk);
    ESP_LOGI(TAG, "API %s", s_noise ? "encrypted (Noise)" : "plaintext (no key set)");
    mdns_announce();
    xTaskCreate(api_task, "esphome_api", BSP_API_STACK, NULL, 4, NULL);
}
