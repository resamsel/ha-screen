#pragma once
#include <stdbool.h>

/* Turns touch samples into draw events for the tap ripple and swipe trail (issue #91).
 * Pure logic, no LVGL: host-tested. */

#define TFX_TRAVEL_PX  12   /* more travel than this since the press makes it a swipe */
#define TFX_SEG_MIN_PX 4    /* shortest trail segment */

typedef enum { TFX_NONE, TFX_TAP, TFX_SEG } tfx_kind_t;
typedef struct { tfx_kind_t kind; int x0, y0, x1, y1; } tfx_ev_t;   /* TAP uses x0,y0 */
typedef struct { bool down, swiping; int sx, sy, lx, ly; } tfx_t;   /* zero-init = idle */

/* Feed one sample (down, x, y); returns the event to draw, if any. x,y are ignored when !down. */
tfx_ev_t tfx_step(tfx_t *t, bool down, int x, int y);
