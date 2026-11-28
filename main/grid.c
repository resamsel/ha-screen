#include <string.h>
#include "grid.h"

int grid_max_rows(int screen_h)
{
    return screen_h < GRID_ROW_H ? 0 : (screen_h + GRID_GAP) / (GRID_ROW_H + GRID_GAP);
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

/* left edge of column col; a card ending before column col ends GAP + 1 px left of it */
static int x_start(int col, int w) { return col * (w + GRID_GAP) / GRID_COLS; }

static int rect_free(uint8_t occ[][GRID_COLS], int r, int c0, int rows, int cols)
{
    for (int y = r; y < r + rows; y++)
        for (int x = c0; x < c0 + cols; x++)
            if (occ[y][x]) return 0;
    return 1;
}

int grid_place(const grid_size_t *cards, int n, int screen_w, int screen_h, grid_rect_t *out)
{
    int maxr = grid_max_rows(screen_h);
    if (maxr > GRID_MAX_ROWS) maxr = GRID_MAX_ROWS;
    if (maxr <= 0) return 0;
    uint8_t occ[GRID_MAX_ROWS][GRID_COLS];
    memset(occ, 0, sizeof occ);
    int pos = 0;                                   /* row-major cursor: never goes back */
    for (int i = 0; i < n; i++) {
        int cols = clampi(cards[i].cols, 1, GRID_COLS);
        int rows = clampi(cards[i].rows, 1, maxr);
        int r, c0;
        for (int p = pos;; p++) {
            r = p / GRID_COLS;
            c0 = p % GRID_COLS;
            if (c0 + cols > GRID_COLS) continue;   /* wrap */
            if (r + rows > maxr) return i;         /* cut off: this card and all after it */
            if (rect_free(occ, r, c0, rows, cols)) break;
        }
        for (int y = r; y < r + rows; y++) memset(&occ[y][c0], 1, cols);
        pos = r * GRID_COLS + c0 + cols;
        out[i].x1 = x_start(c0, screen_w);
        out[i].x2 = x_start(c0 + cols, screen_w) - GRID_GAP - 1;
        out[i].y1 = r * (GRID_ROW_H + GRID_GAP);
        out[i].y2 = (r + rows) * (GRID_ROW_H + GRID_GAP) - GRID_GAP - 1;
    }
    return n;
}
