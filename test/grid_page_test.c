/* Host tests for main/grid_page.c (built with -DLAYOUT_GRID=1). See test/run.sh */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layout.h"
#include "grid.h"
#include "grid_page.h"

static ha_layout_t l;
static grid_block_t b[LAYOUT_MAX_ROWS];

static int parse_sections(const char *sections)
{
    static char buf[16384];
    snprintf(buf, sizeof(buf), "{\"views\":[{\"path\":\"main\",\"type\":\"sections\",\"sections\":%s}]}", sections);
    return layout_parse(buf, "main", &l);
}

#define SEC(...) "{\"type\":\"grid\",\"cards\":[" __VA_ARGS__ "]}"
#define TILE(e) "{\"type\":\"tile\",\"entity\":\"" e "\"}"
#define FULL(e) "{\"type\":\"tile\",\"entity\":\"" e "\",\"grid_options\":{\"columns\":12}}"
#define P (l.pages[0])
#define BLK(i, X1, Y1, X2, Y2) assert(b[i].shown && b[i].x1 == (X1) && b[i].y1 == (Y1) && b[i].x2 == (X2) && b[i].y2 == (Y2))

static void page_blocks_stack_items(void)
{
    assert(parse_sections("[" SEC("{\"type\":\"history-graph\",\"entities\":[\"sensor.a\",\"sensor.b\",\"sensor.c\"]}") "]") == 1);
    assert(grid_page_blocks(&P, 320, 480, b) == 1);
    BLK(0, 0, 0, 319, 131);            /* {12,5}: 398 px, a third each */
    BLK(1, 0, 132, 319, 264);
    BLK(2, 0, 265, 319, 397);
}

static void page_blocks_empty_spot_and_cutoff(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a") ",{\"type\":\"custom:x\",\"grid_options\":{\"columns\":6,\"rows\":2}}," TILE("sensor.b")) "]") == 1);
    assert(grid_page_blocks(&P, 320, 480, b) == 3);
    BLK(0, 0, 0, 155, 72);
    BLK(1, 0, 81, 155, 153);          /* the spot takes 164..319 of rows 0-1 */
    assert(parse_sections("[" SEC(FULL("sensor.1") "," FULL("sensor.2") "," FULL("sensor.3") "," FULL("sensor.4") ","
                                  FULL("sensor.5") "," FULL("sensor.6") "," FULL("sensor.7") "," FULL("sensor.8")) "]") == 1);
    assert(grid_page_blocks(&P, 320, 480, b) == 6);
    for (int i = 0; i < 6; i++) assert(b[i].shown);
    assert(!b[6].shown && !b[7].shown);
}

static void page_blocks_orientation_recut(void)
{
    assert(parse_sections("[" SEC(FULL("sensor.1") "," FULL("sensor.2") "," FULL("sensor.3") "," FULL("sensor.4") ","
                                  FULL("sensor.5") "," FULL("sensor.6") "," FULL("sensor.7") "," FULL("sensor.8")) "]") == 1);
    assert(grid_page_blocks(&P, 480, 320, b) == 4);
    for (int i = 0; i < 4; i++) assert(b[i].shown && b[i].x2 == 479);
    for (int i = 4; i < 8; i++) assert(!b[i].shown);
}

static void text_step(void)
{
    assert(grid_text_step(156, 56, 120, 64) == 0);
    assert(grid_text_step(320, 56, 120, 64) == 0);
    assert(grid_text_step(156, 184, 120, 64) == 0);
    assert(grid_text_step(320, 120, 120, 64) == 1);
    assert(grid_text_step(320, 128, 120, 64) == 2);
    assert(grid_text_step(320, 184, 120, 64) == 2);
    assert(grid_text_step(320, 184, 120, 0) == 0);
}

static void icon_above(void)
{
    assert(grid_icon_above(320, 300, 2) == 96);
    assert(grid_icon_above(368, 448, 2) == 96);
    assert(grid_icon_above(320, 240, 2) == 72);
    assert(grid_icon_above(320, 219, 2) == 0);   /* too short: icon stays beside the value */
    assert(grid_icon_above(320, 300, 1) == 0);   /* only on the 2x step */
    assert(grid_icon_above(320, 300, 0) == 0);
}

static void glance_icon(void)
{
    assert(grid_glance_icon(92, 72, 34) == 24);
    assert(grid_glance_icon(92, 50, 34) == 0);
    assert(grid_glance_icon(92, 110, 34) == 48);   /* today's 2x */
    assert(grid_glance_icon(92, 130, 34) == 72);
    assert(grid_glance_icon(120, 160, 34) == 96);
    assert(grid_glance_icon(60, 300, 34) == 24);   /* narrow: w - 16 = 44 holds no 48 */
}

static void graph_icon(void)
{
    assert(grid_graph_icon(320, 172) == 48);
    assert(grid_graph_icon(199, 300) == 32);
    assert(grid_graph_icon(320, 139) == 32);
}

static void button_icon(void)
{
    assert(grid_button_icon(100, 80, 34) == 24);
    assert(grid_button_icon(100, 100, 34) == 48);   /* today's 2x */
    assert(grid_button_icon(100, 125, 34) == 72);
    assert(grid_button_icon(100, 150, 34) == 96);
    assert(grid_button_icon(60, 300, 34) == 48);
    assert(grid_button_icon(40, 300, 34) == 24);
}

static void row_icon(void)
{
    assert(grid_row_icon(56) == 24);
    assert(grid_row_icon(71) == 24);
    assert(grid_row_icon(72) == 48);
    assert(grid_row_icon(107) == 48);
    assert(grid_row_icon(108) == 72);
}

static void numeric(void)
{
    assert(grid_text_is_numeric("23.5") && grid_text_is_numeric("-1,2 %") && grid_text_is_numeric("12:30"));
    assert(!grid_text_is_numeric("on") && !grid_text_is_numeric("unavailable") && !grid_text_is_numeric("") && !grid_text_is_numeric("2 kWh"));
    assert(!grid_text_is_numeric(NULL));
}

static void fixture(void)
{
    FILE *f = fopen("test/fixtures/thingpulse_dashboard.json", "rb");
    assert(f);
    static char buf[16384];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    assert(layout_parse(buf, "main", &l) == 3);
    assert(!strcmp(l.pages[0].title, "Living") && l.pages[0].ncards == 8 && l.pages[0].count == 7);
    assert(l.pages[1].ncards == 2 && l.pages[1].span == 2 && l.pages[1].cards[0].cols == 3 && l.pages[1].cards[1].cols == 12);
    assert(l.pages[2].ncards == 14 && l.pages[2].count == 16);
    assert(grid_page_blocks(&l.pages[0], 320, 480, b) == 6);
    BLK(0, 0, 0, 155, 72);             /* tile */
    BLK(1, 164, 0, 319, 72);           /* tile */
    BLK(2, 0, 81, 319, 153);           /* layout_options grid_columns 4 -> 12 */
    BLK(3, 0, 162, 155, 316);          /* sensor graph 6x2 */
    BLK(4, 164, 162, 319, 316);        /* entity 6x2; the custom card's spot is 0..155 of rows 4-5 */
    assert(!b[5].shown && !b[6].shown); /* the later heading would need row 7: it and the last tile are cut off */
}

static void corner_dx(void)
{
    assert(grid_corner_dx(0, 0) == 0);          /* square corners */
    assert(grid_corner_dx(48, 0) == 48);        /* the very edge row: the whole radius */
    assert(grid_corner_dx(48, 6) == 25);        /* 48 - floor(sqrt(48^2 - 42^2)) = 48 - 23 */
    assert(grid_corner_dx(48, 14) == 15);       /* near the diagonal: 48 - floor(33.9) */
    assert(grid_corner_dx(48, 47) == 1);
    assert(grid_corner_dx(48, 48) == 0);
    assert(grid_corner_dx(48, 200) == 0);
    assert(grid_corner_dx(48, -3) == 48);
}

int main(void)
{
    corner_dx();
    page_blocks_stack_items();
    page_blocks_empty_spot_and_cutoff();
    page_blocks_orientation_recut();
    text_step();
    icon_above();
    glance_icon();
    graph_icon();
    button_icon();
    row_icon();
    numeric();
    fixture();
    puts("grid_page: ok");
    return 0;
}
