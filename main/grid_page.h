#pragma once
/* A dashboard page laid out on HA's card grid (ThingPulse board): blocks per item, text growth. */
#include <stdbool.h>
#include <stdint.h>
#include "layout.h"

#if LAYOUT_GRID
typedef struct { int16_t x1, y1, x2, y2; bool shown; } grid_block_t;

/* Block of every item of page pg (index = item index). Items of cards that are cut off get
 * shown = false. Items of one card are stacked in its block (item i of n: height/n, the last
 * takes the remainder). Empty spots take their space but have no items. Returns the number of
 * cards kept. */
int grid_page_blocks(const layout_page_t *pg, int screen_w, int screen_h, grid_block_t out[LAYOUT_MAX_ROWS]);
#endif

/* 0 = today's text size; 1 and 2 = larger steps when the block holds 1.5x / 2x what today's
 * layout needs (need_w x need_h) */
int grid_text_step(int block_w, int block_h, int need_w, int need_h);
/* Big icon above the value (issue #96): its size (even) on a 2x-step tile of block_h px height
 * with room for it, else 0 (icon stays beside the value) */
int grid_icon_above(int block_w, int block_h, int step);
/* Glance cell (w x h px) holding text_h px of text: the icon size it gets (even): 96, 72 or 48
 * when the cell has room, 24 when only the small one fits, else 0 (issue #96) */
int grid_glance_icon(int w, int h, int text_h);
/* Icon at a graph card's top right: 48 px in a block of at least 200 x 140, else 32 (issue #96) */
int grid_graph_icon(int block_w, int block_h);
/* Button icon above name and state (issue #96): 96, 72 or 48 px when the button (inner = usable
 * width, h = height, text_h = its text) has room, 24 when only that fits, else 0 */
int grid_button_icon(int inner, int h, int text_h);
/* Entities-card row of h px: icon size 24, 48 (rows from 72 px) or 72 (from 108 px); the row's
 * text goes up with it: latin_16, 22, 28 (issue #96) */
int grid_row_icon(int row_h);
/* Rounded screen corners: how far the corner arc (radius r) reaches in from the side edge at
 * dy px from the top or bottom edge (0 once dy >= r) */
int grid_corner_dx(int r, int dy);
/* only digits, space and . , - + % : (the glyphs of the clock fonts the big steps use) */
bool grid_text_is_numeric(const char *s);
