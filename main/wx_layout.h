/* Sizes of the weather card's big layout (issue #96): huge icon and temperature, taller
 * forecast row. Plain C, no LVGL, so it runs in the host tests */
#pragma once

#define WX_CLOCK_N 10   /* lv_font_clock_24,28,32,36,40,44,48,56,64,72 */

typedef struct {
    int big;            /* 0: today's layout, the rest is unset */
    int cur_h;          /* current-weather area height */
    int fc_h;           /* forecast row height, 0 without a forecast */
    int icon;           /* current icon size (even) */
    int temp_font;      /* index into the clock fonts */
    int fc_icon;        /* forecast icon size (even) */
    int fc_colw;        /* narrowest forecast column */
    int fc_big_text;    /* forecast text: 0 latin 12/16/12, 1: 16/22/16, 2: 22/28/22 (day/high/low) */
    int cond_h;         /* condition line below the icon row (28: latin_22, 36: latin_28) */
    int show_name;      /* 1 when the name line fits on top */
} wx_geom_t;

/* w, h: the card's inner size; forecast: show_forecast is on; digit_w[k]: width of "-88.8"
 * in clock font k */
wx_geom_t wx_layout(int w, int h, int forecast, const int digit_w[WX_CLOCK_N]);
