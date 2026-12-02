#include "wx_layout.h"

#define WX_MIN_H    110   /* smallest current-weather area for the big layout */
#define WX_MIN_W    200
#define WX_ICON_MAX 140
#define WX_ICON_MIN 64
#define WX_GAP      12    /* between icon and temperature */
#define WX_UNIT_W   40    /* room for the unit next to the temperature */
#define WX_COND_BIG 220   /* current area this tall: condition in latin_36 */
#define WX_NAME_H   26    /* name line above the icon row (latin_22) */
#define FC_H_MIN    72
#define FC_H_MAX    150
#define FC_GAPS     16    /* FC_TOP + FC_BOTTOM in main.c */

static int clamp(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

wx_geom_t wx_layout(int w, int h, int forecast, const int digit_w[WX_CLOCK_N])
{
    wx_geom_t g = {0};
    g.fc_h = forecast ? clamp(h * 30 / 100, FC_H_MIN, FC_H_MAX) : 0;
    g.cur_h = forecast ? h - g.fc_h - FC_GAPS : h;
    if (g.cur_h < WX_MIN_H || w < WX_MIN_W) return (wx_geom_t){0};
    g.cond_h = g.cur_h >= WX_COND_BIG ? 48 : 36;
    int icon = (g.cur_h - g.cond_h < WX_ICON_MAX ? g.cur_h - g.cond_h : WX_ICON_MAX) & ~1;
    int k = WX_CLOCK_N - 1;
    while (k > 0 && icon + WX_GAP + digit_w[k] + WX_UNIT_W > w) k--;
    int room = (w - WX_GAP - digit_w[k] - WX_UNIT_W) & ~1;   /* font 0 still too wide: shrink the icon */
    if (icon > room) icon = room;
    if (icon < WX_ICON_MIN) return (wx_geom_t){0};
    g.big = 1;
    g.icon = icon;
    g.temp_font = k;
    g.show_name = g.cur_h - icon - g.cond_h >= WX_NAME_H;
    if (forecast) {
        g.fc_icon = clamp(g.fc_h - 66, 26, 64) & ~1;
        g.fc_colw = g.fc_icon + 12;
        g.fc_big_text = g.fc_h >= 110 ? 2 : g.fc_h >= 90 ? 1 : 0;
    }
    return g;
}
