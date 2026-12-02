#include "touchfx.h"

static long dist2(int ax, int ay, int bx, int by)
{
    long dx = ax - bx, dy = ay - by;
    return dx * dx + dy * dy;
}

tfx_ev_t tfx_step(tfx_t *t, bool down, int x, int y)
{
    tfx_ev_t e = { TFX_NONE, 0, 0, 0, 0 };
    if (down) {
        if (!t->down) {                         /* press */
            t->down = true; t->swiping = false;
            t->sx = t->lx = x; t->sy = t->ly = y;
            return e;
        }
        if (!t->swiping) {
            if (dist2(x, y, t->sx, t->sy) <= (long)TFX_TRAVEL_PX * TFX_TRAVEL_PX) {
                t->lx = x; t->ly = y;           /* jitter: remember where the tap ends */
                return e;
            }
            t->swiping = true;                  /* trail starts at the press point */
            t->lx = t->sx; t->ly = t->sy;
        }
        if (dist2(x, y, t->lx, t->ly) >= (long)TFX_SEG_MIN_PX * TFX_SEG_MIN_PX) {
            e.kind = TFX_SEG; e.x0 = t->lx; e.y0 = t->ly; e.x1 = x; e.y1 = y;
            t->lx = x; t->ly = y;
        }
        return e;
    }
    if (t->down && !t->swiping) { e.kind = TFX_TAP; e.x0 = t->lx; e.y0 = t->ly; }
    t->down = t->swiping = false;
    return e;
}
