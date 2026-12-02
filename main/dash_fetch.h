/* Reads a Home Assistant dashboard config (and other websocket API results). */
#pragma once
#include <stdbool.h>

/* Returns the malloc'd lovelace/config result message for dashboard url_path ("" =
 * none chosen: then only the list is fetched), or NULL. Caller frees it. If list_cb is given, it
 * gets the lovelace/dashboards/list result from the same session (or NULL) before the config is
 * fetched, so the two are never in RAM together. */
typedef void (*dash_list_cb_t)(const char *list, void *arg);
char *dash_fetch_config(const char *url_path, dash_list_cb_t list_cb, void *arg);

/* A short authenticated websocket session for several requests in a row */
typedef struct dash_ws dash_ws_t;
dash_ws_t *dash_ws_open(void);                         /* NULL on failure */
/* body: the request without its id, e.g. "\"type\":\"get_config\"". Returns the malloc'd
 * result message (caller frees) or NULL. */
char *dash_ws_call(dash_ws_t *d, const char *body);
/* The same, with the reply passed through the filter k (json_keep.h) while it arrives, so it
 * needn't fit in RAM whole. k is reset for it and left with its names and fields. */
#include "json_keep.h"
char *dash_ws_call_keep(dash_ws_t *d, const char *body, json_keep_t *k);
void dash_ws_close(dash_ws_t *d);
/* Subscription events ("type":"event") go to cb, which owns msg (free it). Runs on the
 * websocket client's task. */
typedef void (*dash_event_cb_t)(char *msg, void *arg);
void dash_ws_set_event_cb(dash_ws_t *d, dash_event_cb_t cb, void *arg);
/* False once the connection failed or closed */
bool dash_ws_alive(dash_ws_t *d);
