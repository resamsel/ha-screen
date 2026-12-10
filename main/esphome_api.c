/* ESPHome native API, plaintext, read-only (issue #77 step 1).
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
#include "bsp_board.h"
#if BSP_HAS_BATTERY
#include "bsp_battery.h"
#endif
#if BSP_HAS_SHTC3
#include "bsp_shtc3.h"
#endif
#include "ha_client.h"
#include "esphome_api.h"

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
};
enum { ENT_SENSOR, ENT_BINARY, ENT_TEXT };
enum { SC_NONE = 0, SC_MEASUREMENT = 1, SC_TOTAL_INCREASING = 2 };
#define CATEGORY_DIAGNOSTIC 2

typedef struct {
    uint32_t key;
    uint8_t kind;
    const char *object_id, *name, *unit, *device_class;
    uint8_t state_class;
    int8_t decimals;
} entity_t;

enum { K_RSSI = 1, K_HEAP, K_UPTIME, K_FIRMWARE, K_BATTERY, K_USB, K_TEMP, K_HUMIDITY };

static const entity_t s_ents[] = {
    {K_RSSI, ENT_SENSOR, "wifi_signal", "Wi-Fi signal", "dBm", "signal_strength", SC_MEASUREMENT, 0},
    {K_HEAP, ENT_SENSOR, "free_heap", "Free heap", "B", "data_size", SC_MEASUREMENT, 0},
    {K_UPTIME, ENT_SENSOR, "uptime", "Uptime", "s", "duration", SC_TOTAL_INCREASING, 0},
    {K_FIRMWARE, ENT_TEXT, "firmware", "Firmware", NULL, NULL, SC_NONE, 0},
#if BSP_HAS_BATTERY
    {K_BATTERY, ENT_SENSOR, "battery", "Battery", "%", "battery", SC_MEASUREMENT, 0},
    {K_USB, ENT_BINARY, "usb", "USB", NULL, "plug", SC_NONE, 0},
#endif
#if BSP_HAS_SHTC3
    {K_TEMP, ENT_SENSOR, "temperature", "Temperature", "°C", "temperature", SC_MEASUREMENT, 1},
    {K_HUMIDITY, ENT_SENSOR, "humidity", "Humidity", "%", "humidity", SC_MEASUREMENT, 0},
#endif
};
#define ENT_COUNT (sizeof(s_ents) / sizeof(s_ents[0]))

/* ---- protobuf writer ---- */
typedef struct { uint8_t buf[512]; size_t len; } pb_t;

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

/* ---- connection ---- */
static int s_client = -1;
static bool s_subscribed;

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

static bool send_msg(uint32_t type, const pb_t *body)
{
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
    pb_str(&p, 6, BSP_BOARD_NAME);
    pb_str(&p, 8, "resamsel.ha-screen");      /* project_name: HA shows it with the version */
    pb_str(&p, 9, app->version);
    pb_str(&p, 12, "ha-screen");
    pb_str(&p, 13, ha_client_board_name());
    return send_msg(MSG_DEVICE_INFO_RESP, &p);
}

static bool send_list(void)
{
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
        default:
            pb_u32(&p, 7, CATEGORY_DIAGNOSTIC);
            type = MSG_LIST_TEXT_SENSOR;
            break;
        }
        if (!send_msg(type, &p)) return false;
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
        return send_states();
    case MSG_PING_REQ:       return send_msg(MSG_PING_RESP, NULL);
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

/* Read one frame; false on a closed or broken connection */
static bool read_frame(void)
{
    uint8_t pre;
    uint32_t len, type;
    if (!recv_all(&pre, 1) || pre != 0x00) {
        if (pre == 0x01) ESP_LOGW(TAG, "client wants encryption; this board speaks plaintext only");
        return false;
    }
    if (!recv_varint(&len) || !recv_varint(&type)) return false;
    uint8_t skip[64];
    while (len) {        /* the requests we act on carry nothing we need */
        size_t n = len < sizeof(skip) ? len : sizeof(skip);
        if (!recv_all(skip, n)) return false;
        len -= n;
    }
    return handle(type);
}

static void client_close(void)
{
    if (s_client >= 0) close(s_client);
    s_client = -1;
    s_subscribed = false;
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
        {"project_name", "resamsel.ha-screen"},
        {"project_version", app->version},
        {"friendly_name", ha_client_board_name()},
    };
    esp_err_t err = mdns_service_add(s_host, "_esphomelib", "_tcp", API_PORT, txt, sizeof(txt) / sizeof(txt[0]));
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
        struct timeval tv = {.tv_sec = 1};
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
        if (now - pushed >= STATE_PUSH_MS) {
            pushed = now;
            mdns_refresh();
            if (s_subscribed && !send_states()) client_close();
        }
    }
}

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
    mdns_announce();
    xTaskCreate(api_task, "esphome_api", 4096, NULL, 4, NULL);
}
