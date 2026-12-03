#include <string.h>
#include "grid.h"
#include "grid_page.h"

#if LAYOUT_GRID
int grid_page_blocks(const layout_page_t *pg, int screen_w, int screen_h, grid_block_t out[LAYOUT_MAX_ROWS])
{
    grid_size_t sz[LAYOUT_MAX_CARDS];
    grid_rect_t r[LAYOUT_MAX_CARDS];
    memset(out, 0, sizeof(grid_block_t) * LAYOUT_MAX_ROWS);
    int n = pg->ncards > LAYOUT_MAX_CARDS ? LAYOUT_MAX_CARDS : pg->ncards;
    for (int k = 0; k < n; k++) sz[k] = (grid_size_t){ pg->cards[k].cols, pg->cards[k].rows };
    int kept = grid_place(sz, n, screen_w, screen_h, r);
    for (int k = 0; k < kept; k++) {
        const layout_card_t *c = &pg->cards[k];
        int h = r[k].y2 - r[k].y1 + 1;
        for (int j = 0; j < c->n && c->first + j < LAYOUT_MAX_ROWS; j++) {
            grid_block_t *o = &out[c->first + j];
            o->x1 = r[k].x1;
            o->x2 = r[k].x2;
            o->y1 = r[k].y1 + j * h / c->n;
            o->y2 = j == c->n - 1 ? r[k].y2 : r[k].y1 + (j + 1) * h / c->n - 1;
            o->shown = true;
        }
    }
    return kept;
}
#endif

int grid_text_step(int block_w, int block_h, int need_w, int need_h)
{
    if (need_w <= 0 || need_h <= 0) return 0;
    if (block_w >= 2 * need_w && block_h >= 2 * need_h) return 2;
    if (block_w >= need_w * 3 / 2 && block_h >= need_h * 3 / 2) return 1;
    return 0;
}

int grid_icon_above(int block_w, int block_h, int step)
{
    (void)block_w;                      /* the 2x step already needs the width */
    if (step != 2 || block_h < 220) return 0;
    return block_h >= 260 ? 96 : 72;
}

int grid_glance_icon(int w, int h, int text_h)
{
    static const int sz[] = { 96, 72, 48 };
    for (int k = 0; k < 3; k++)
        if (h - 16 >= text_h + 4 + sz[k] && w - 16 >= sz[k]) return sz[k];
    return h - 8 >= text_h + 2 + 24 ? 24 : 0;
}

int grid_graph_icon(int block_w, int block_h)
{
    return block_w >= 200 && block_h >= 140 ? 48 : 32;
}

int grid_button_icon(int inner, int h, int text_h)
{
    static const int sz[] = { 96, 72, 48 };
    for (int k = 0; k < 3; k++)
        if (h - 12 >= text_h + 4 + sz[k] && inner >= sz[k]) return sz[k];
    return h - 8 >= text_h + 2 + 24 ? 24 : 0;
}

int grid_row_icon(int row_h)
{
    return row_h >= 108 ? 72 : row_h >= 72 ? 48 : 24;
}

int grid_corner_dx(int r, int dy)
{
    if (r <= 0 || dy >= r) return 0;
    if (dy < 0) dy = 0;
    const int e = r - dy;                       /* rows above the arc's centre */
    int s = 0;
    while ((s + 1) * (s + 1) <= r * r - e * e) s++;   /* floor(sqrt), no libm */
    return r - s;
}

bool grid_text_is_numeric(const char *s)
{
    if (!s || !*s) return false;
    for (; *s; s++)
        if (!strchr("0123456789 .,-+%:", *s)) return false;
    return true;
}
