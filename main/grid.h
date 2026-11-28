#pragma once
/* HA sections-view card grid (ThingPulse board): 12 columns, 56 px rows, 8 px gaps.
 * Pure C, no LVGL: tested on the host (test/grid_test.c). */
#include <stdint.h>

#define GRID_COLS 12
#define GRID_ROW_H 56
#define GRID_GAP 8
#define GRID_MAX_ROWS 12                 /* occupancy map height, >= grid_max_rows of any supported screen */

typedef struct { uint8_t cols, rows; } grid_size_t;          /* a card's size in grid units */
typedef struct { int16_t x1, y1, x2, y2; } grid_rect_t;      /* inclusive pixel rectangle, 0,0 = top left of the grid */

/* Whole rows that fit into screen_h */
int grid_max_rows(int screen_h);
/* Places cards[0..n) in order like HA's CSS grid (sparse auto-flow); returns how many are kept
 * (a prefix: the first card that would pass the bottom and every card after it are dropped).
 * out[i] is valid for i < kept. A card taller than the screen is clamped to it. */
int grid_place(const grid_size_t *cards, int n, int screen_w, int screen_h, grid_rect_t *out);
