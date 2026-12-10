#pragma once
#include <stdbool.h>

/* ESPHome native API (plaintext; issue #77): diagnostics as sensors, settings as switches / numbers.
 * Serves TCP 6053 and announces _esphomelib._tcp over mDNS so Home Assistant
 * discovers the board as an ESPHome device. Safe to call more than once: only
 * the first call (after Wi-Fi has an IP) starts the server. */
void esphome_api_start(void);

/* Settings Home Assistant can change (switch / number entities) */
typedef enum {
    ES_DARK, ES_LANDSCAPE, ES_PRES, ES_PRES_SECS, ES_BRIGHTNESS, ES_NIGHT, ES_NIGHT_BRI,
    ES_SCR_TO, ES_AUTOROT, ES_MOTION, ES_SAVER,
    ES_PAGE, ES_DASH, ES_VIEW, ES_NOTIFY,   /* number, selects, text */
    ES_COUNT
} esphome_setting_t;

/* Called on the API task when HA changes a setting: value for switches (0 / 1) and numbers
 * (ES_PAGE counted from 1), text for ES_NOTIFY ("" = dismiss) and the selects (the option,
 * index in value). Apply it the way the board's own controls do; the new state is read back
 * through ha_client_get_local and the board callback. */
typedef void (*esphome_cmd_cb_t)(esphome_setting_t setting, float value, const char *text);
void esphome_api_set_cmd_cb(esphome_cmd_cb_t cb);

/* What the board shows: the select options and states, the page, the notification */
#define ESPHOME_MAX_OPTIONS 8
typedef struct {
    int ndash, cur_dash, nview, cur_view;   /* cur_* = -1: none */
    int npages, page;                        /* page counted from 0 */
    char dash[ESPHOME_MAX_OPTIONS][32], view[ESPHOME_MAX_OPTIONS][32];
    char notify[256];                        /* "" = none shown */
} esphome_board_t;
typedef void (*esphome_board_cb_t)(esphome_board_t *out);
void esphome_api_set_board_cb(esphome_board_cb_t cb);

/* Firmware update entity: what HA's update card shows, read on the API task */
typedef struct {
    bool in_progress;             /* a check, or the restart into update mode */
    int pct;                      /* -1: no progress to show */
    char current[32], latest[32]; /* latest "" = not checked yet (HA then shows current) */
    char summary[64];             /* the last OTA status */
} esphome_update_t;
typedef void (*esphome_update_cb_t)(esphome_update_t *out);
/* install: true = Install (update to latest), false = check for a new version */
typedef void (*esphome_update_cmd_cb_t)(bool install);
void esphome_api_set_update_cb(esphome_update_cb_t read, esphome_update_cmd_cb_t cmd);
/* HA states over the API (issue #77 step 4). The HA task names the entities live updates
 * follow; once HA's integration has subscribed to them, their states arrive through the
 * callback as subscribe_entities-style events (heap JSON, the callee frees it), batched. */
void esphome_api_set_ha_entities(const char *const *ids, int n);   /* copied */
bool esphome_api_ha_live(void);       /* HA is subscribed to the current list */
typedef void (*esphome_ha_state_cb_t)(char *json);
typedef void (*esphome_ha_live_cb_t)(void);                        /* esphome_api_ha_live() changed */
void esphome_api_set_ha_state_cb(esphome_ha_state_cb_t states, esphome_ha_live_cb_t live);
