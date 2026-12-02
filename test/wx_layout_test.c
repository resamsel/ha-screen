#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "wx_layout.h"

static const int dw[WX_CLOCK_N] = {60, 70, 80, 90, 100, 110, 120, 140, 160, 180};

static void small_stays_small(void) { assert(wx_layout(300, 100, 0, dw).big == 0); assert(wx_layout(190, 300, 0, dw).big == 0); }
static void threshold(void) { assert(wx_layout(200, 110, 0, dw).big == 1); }
static void no_forecast_icon_cap(void)
{
    wx_geom_t g = wx_layout(480, 320, 0, dw);
    assert(g.big && g.fc_h == 0 && g.icon == 140 && g.temp_font == 9 && g.cur_h == 320 && g.cond_h == 48);
    assert(wx_layout(300, 150, 0, dw).cond_h == 36);
}
static void forecast_row_scales(void)
{
    wx_geom_t g = wx_layout(480, 320, 1, dw);
    assert(g.big == 1 && g.fc_h > 72 && g.fc_h <= 150 && g.fc_icon > 26 && g.fc_icon <= 64);
    assert(g.fc_colw == g.fc_icon + 12 && g.cur_h >= 110);
}
static void fits_width(void)
{
    for (int w = 200; w <= 480; w += 10)
        for (int h = 110; h <= 480; h += 10)
            for (int f = 0; f < 2; f++) {
                wx_geom_t g = wx_layout(w, h, f, dw);
                if (!g.big) continue;
                assert(g.icon + 12 + dw[g.temp_font] + 40 <= w && g.icon % 2 == 0 && g.fc_icon % 2 == 0);
                assert(g.icon + g.cond_h + (g.show_name ? 26 : 0) <= g.cur_h);
            }
}
static void forecast_text_tiers(void)
{
    assert(wx_layout(480, 320, 1, dw).fc_big_text == 1);   /* fc_h 96 */
    assert(wx_layout(320, 480, 1, dw).fc_big_text == 2);   /* fc_h 144 */
    assert(wx_layout(320, 480, 1, dw).fc_h == 144);
}
static void forecast_too_small_falls_back(void) { assert(wx_layout(300, 170, 1, dw).big == 0); }
static void wide_digits_shrink_icon(void)       /* temperature too wide even at font 0: icon gives way */
{
    static const int fat[WX_CLOCK_N] = {100, 110, 120, 130, 140, 150, 160, 170, 180, 190};
    wx_geom_t g = wx_layout(220, 300, 0, fat);
    assert(g.big && g.temp_font == 0 && g.icon == 68);
    assert(wx_layout(200, 300, 0, fat).big == 0);   /* would need an icon under 64 */
}

int main(void)
{
    small_stays_small(); threshold(); no_forecast_icon_cap(); forecast_row_scales(); fits_width();
    forecast_text_tiers(); forecast_too_small_falls_back(); wide_digits_shrink_icon();
    puts("wx_layout_test: ok");
    return 0;
}
