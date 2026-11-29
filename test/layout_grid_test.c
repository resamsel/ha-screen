/* Host tests for the ThingPulse card grid in main/layout.c (built with -DLAYOUT_GRID=1). See test/run.sh */
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "layout.h"
#include "grid.h"

static ha_layout_t l;

static int parse_sections(const char *sections)
{
    static char buf[16384];
    snprintf(buf, sizeof(buf), "{\"views\":[{\"path\":\"main\",\"type\":\"sections\",\"sections\":%s}]}", sections);
    return layout_parse(buf, "main", &l);
}

#define TILE(e) "{\"type\":\"tile\",\"entity\":\"" e "\"}"
#define TILE_GO(e, go) "{\"type\":\"tile\",\"entity\":\"" e "\",\"grid_options\":" go "}"
#define SEC(...) "{\"type\":\"grid\",\"cards\":[" __VA_ARGS__ "]}"
#define P (l.pages[0])
#define SIZE(k, c, r) assert(P.cards[k].cols == (c) && P.cards[k].rows == (r))

static void sizes_of(const char *go_json, int *cols, int *rows)
{
    char sec[512];
    snprintf(sec, sizeof sec, "[" SEC("{\"type\":\"tile\",\"entity\":\"sensor.a\",\"grid_options\":%s}") "]", go_json);
    assert(parse_sections(sec) == 1 && P.ncards == 1);
    *cols = P.cards[0].cols;
    *rows = P.cards[0].rows;
}

static void defaults(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.t") ","
        "{\"type\":\"button\",\"entity\":\"light.b\"},"
        "{\"type\":\"gauge\",\"entity\":\"sensor.g\"},"
        "{\"type\":\"history-graph\",\"entities\":[\"sensor.h1\",\"sensor.h2\",\"sensor.h3\"]},"
        "{\"type\":\"entities\",\"entities\":[\"sensor.e1\",\"sensor.e2\",\"sensor.e3\"]},"
        "{\"type\":\"glance\",\"entities\":[\"sensor.c1\",\"sensor.c2\",\"sensor.c3\",\"sensor.c4\",\"sensor.c5\"]},"
        "{\"type\":\"todo-list\",\"entity\":\"todo.x\"},"
        "{\"type\":\"picture-entity\",\"entity\":\"camera.c\"}") "]") == 1);
    assert(P.ncards == 8);
    SIZE(0, 6, 1); SIZE(1, 6, 2); SIZE(2, 12, 4); SIZE(3, 12, 5);
    SIZE(4, 12, 3); SIZE(5, 12, 3); SIZE(6, 12, 6); SIZE(7, 12, 4);
    assert(P.cards[3].n == 3 && P.cards[3].first == 3 && P.cards[4].first == 6);
    for (int k = 1; k < P.ncards; k++) assert(P.cards[k].first == P.cards[k - 1].first + P.cards[k - 1].n);
    assert(P.cards[P.ncards - 1].first + P.cards[P.ncards - 1].n == P.count);
    /* auto rows from the entity count */
    assert(parse_sections("[" SEC("{\"type\":\"entities\",\"entities\":[\"sensor.e1\"]}") "]") == 1);
    SIZE(0, 12, 1);
    /* more defaults: sensor graph, entity, thermostat, calendar, weather, clock, button without icon */
    assert(parse_sections("[" SEC("{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"sensor.s\"},"
        "{\"type\":\"entity\",\"entity\":\"sensor.e\"},"
        "{\"type\":\"thermostat\",\"entity\":\"climate.c\"},"
        "{\"type\":\"calendar\",\"entities\":[\"calendar.a\"]},"
        "{\"type\":\"weather-forecast\",\"entity\":\"weather.w\",\"forecast_type\":\"daily\"},"
        "{\"type\":\"clock\"},"
        "{\"type\":\"button\",\"entity\":\"light.b\",\"show_icon\":false}") "]") == 1);
    SIZE(0, 6, 2); SIZE(1, 6, 2); SIZE(2, 12, 5); SIZE(3, 12, 6); SIZE(4, 12, 4); SIZE(5, 6, 1); SIZE(6, 3, 1);
}

static void grid_options(void)
{
    int c, r;
    sizes_of("{\"columns\":12,\"rows\":2}", &c, &r); assert(c == 12 && r == 2);
    sizes_of("{\"columns\":\"full\"}", &c, &r); assert(c == 12 && r == 1);
    sizes_of("{\"rows\":\"auto\"}", &c, &r); assert(c == 6 && r == 1);
}

static void grid_options_garbage(void)
{
    int c, r;
    sizes_of("{\"columns\":0}", &c, &r); assert(c == 6);
    sizes_of("{\"columns\":-3}", &c, &r); assert(c == 6);
    sizes_of("{\"columns\":\"x\"}", &c, &r); assert(c == 6);
    sizes_of("{\"columns\":null}", &c, &r); assert(c == 6);
    sizes_of("{\"columns\":13}", &c, &r); assert(c == 12);
    sizes_of("{\"columns\":3.5}", &c, &r); assert(c == 3);
    sizes_of("{\"rows\":0}", &c, &r); assert(r == 1);
    sizes_of("{\"rows\":-1}", &c, &r); assert(r == 1);
    sizes_of("{\"rows\":100}", &c, &r); assert(r == GRID_MAX_ROWS);
    sizes_of("7", &c, &r); assert(c == 6 && r == 1);
}

static void layout_options_converted(void)
{
    assert(parse_sections("[" SEC("{\"type\":\"tile\",\"entity\":\"sensor.a\",\"layout_options\":{\"grid_columns\":2,\"grid_rows\":3}},"
        "{\"type\":\"tile\",\"entity\":\"sensor.b\",\"layout_options\":{\"grid_columns\":4}},"
        "{\"type\":\"tile\",\"entity\":\"sensor.c\",\"layout_options\":{\"grid_columns\":\"full\"}},"
        "{\"type\":\"tile\",\"entity\":\"sensor.d\",\"layout_options\":{\"grid_columns\":4},\"grid_options\":{\"columns\":3}}") "]") == 1);
    SIZE(0, 6, 3); SIZE(1, 12, 1); SIZE(2, 12, 1); SIZE(3, 3, 1);
}

static void column_span(void)
{
    assert(parse_sections("[{\"type\":\"grid\",\"column_span\":2,\"cards\":[" TILE("sensor.a") ","
        TILE_GO("sensor.b", "{\"columns\":24}") "," TILE_GO("sensor.c", "{\"columns\":\"full\"}") "]}]") == 1);
    assert(P.span == 2);
    SIZE(0, 3, 1); SIZE(1, 12, 1); SIZE(2, 12, 1);
    assert(parse_sections("[{\"type\":\"grid\",\"column_span\":3,\"cards\":[" TILE("sensor.a") "]}]") == 1);
    assert(P.span == 3 && P.cards[0].cols == 2);
    assert(parse_sections("[{\"type\":\"grid\",\"column_span\":0,\"cards\":[" TILE("sensor.a") "]}]") == 1 && P.span == 1);
    assert(parse_sections("[{\"type\":\"grid\",\"column_span\":\"a\",\"cards\":[" TILE("sensor.a") "]}]") == 1 && P.span == 1);
    assert(parse_sections("[{\"type\":\"grid\",\"column_span\":9,\"cards\":[" TILE("sensor.a") "]}]") == 1 && P.span == 4);
}


#define HEAD(t) "{\"type\":\"heading\",\"heading\":\"" t "\"}"

static int ranges_ok(const layout_page_t *pg)
{
    int sum = 0;
    for (int k = 0; k < pg->ncards; k++) {
        if (pg->cards[k].first != sum) return 0;
        sum += pg->cards[k].n;
    }
    return sum == pg->count;
}

static void heading_first_is_title(void)
{
    assert(parse_sections("[" SEC(HEAD("Climate") "," TILE("sensor.a") "," TILE("sensor.b")) "]") == 1);
    assert(!strcmp(P.title, "Climate") && P.ncards == 2 && ranges_ok(&P));
}

static void heading_later_is_row(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a") "," HEAD("Lights") "," TILE("sensor.b")) "]") == 1);
    assert(P.ncards == 3 && P.cards[1].n == 1);
    SIZE(1, 12, 1);
    assert(P.items[1].kind == LAYOUT_HEADING && !strcmp(P.items[1].name, "Lights") && P.title[0] == 0);
    assert(ranges_ok(&P));
}

static void heading_empty_skipped(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a") ",{\"type\":\"heading\"}") "]") == 1);
    assert(P.ncards == 1);
}

static void unsupported_keeps_spot(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a") ",{\"type\":\"custom:foo-card\",\"grid_options\":{\"columns\":6,\"rows\":2}},"
        "{\"type\":\"markdown\"}," TILE("sensor.b")) "]") == 1);
    assert(P.ncards == 4 && P.count == 2 && P.cards[1].n == 0 && P.cards[2].n == 0);
    SIZE(1, 6, 2); SIZE(2, 12, 3);
    assert(ranges_ok(&P));
    assert(parse_sections("[" SEC(TILE("sensor.a") ",{\"type\":\"tile\"}") "]") == 1);
    assert(P.ncards == 2 && P.cards[1].n == 0);
}

static void conditional_spot_keeps_cond(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a") ",{\"type\":\"conditional\",\"conditions\":[{\"entity\":\"sun.sun\",\"state\":\"above_horizon\"}],"
        "\"card\":{\"type\":\"markdown\"}}") "]") == 1);
    assert(P.ncards == 2 && P.cards[1].n == 0 && P.cards[1].cond == 1);
}

static void item_cap_keeps_ranges(void)
{
    char sec[4096] = "[" "{\"type\":\"grid\",\"cards\":[" TILE("sensor.t") ",{\"type\":\"entities\",\"entities\":[";
    for (int i = 0; i < 20; i++) snprintf(sec + strlen(sec), sizeof sec - strlen(sec), "%s\"sensor.e%d\"", i ? "," : "", i);
    strcat(sec, "]}," TILE("sensor.after") "]}]");
    assert(parse_sections(sec) == 1);
    assert(P.count == 16 && P.ncards == 2 && P.cards[1].n == 15 && ranges_ok(&P));
    strcpy(sec, "[{\"type\":\"grid\",\"cards\":[");
    for (int i = 0; i < 17; i++) snprintf(sec + strlen(sec), sizeof sec - strlen(sec), "%s{\"type\":\"tile\",\"entity\":\"sensor.t%d\"}", i ? "," : "", i);
    strcat(sec, "]}]");
    assert(parse_sections(sec) == 1);
    assert(P.ncards == 16 && P.count == 16 && ranges_ok(&P));
}


static bool reject_b(const char *entity, layout_kind_t kind, void *ctx)
{
    (void)kind;
    return strcmp(entity, (const char *)ctx) != 0;
}

static void filter_keeps_spot(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a") "," TILE("sensor.b") "," TILE("sensor.c")) "]") == 1);
    assert(layout_filter(&l, reject_b, "sensor.b") == 1);
    assert(P.ncards == 3 && P.cards[1].n == 0 && P.count == 2 && P.cards[2].first == 1 && ranges_ok(&P));
    assert(!strcmp(P.items[1].entity, "sensor.c"));
}

static void filter_partial_card(void)
{
    assert(parse_sections("[" SEC("{\"type\":\"entities\",\"entities\":[\"sensor.x\",\"sensor.b\",\"sensor.y\"]}") "]") == 1);
    assert(layout_filter(&l, reject_b, "sensor.b") == 1);
    assert(P.cards[0].n == 2 && P.count == 2 && !strcmp(P.items[1].entity, "sensor.y"));
}

static void only_empty_spots_page_dropped(void)
{
    assert(parse_sections("[" SEC("{\"type\":\"custom:x\"},{\"type\":\"markdown\"}") "," SEC(TILE("sensor.a")) "]") == 1);
    assert(!strcmp(P.items[0].entity, "sensor.a"));
    assert(parse_sections("[" SEC(TILE("sensor.a")) "," SEC(TILE("sensor.b") ",{\"type\":\"markdown\"}") "]") == 2);
    assert(layout_filter(&l, reject_b, "sensor.b") == 1 && l.count == 1 && !strcmp(P.items[0].entity, "sensor.a"));
    assert(parse_sections("[" SEC(TILE("sensor.b")) "]") == 1);
    assert(layout_filter(&l, reject_b, "sensor.b") == 0);
}

static int place_page(const layout_page_t *pg, int w, int h, grid_rect_t *r)
{
    grid_size_t c[LAYOUT_MAX_CARDS];
    for (int k = 0; k < pg->ncards; k++) c[k] = (grid_size_t){ pg->cards[k].cols, pg->cards[k].rows };
    return grid_place(c, pg->ncards, w, h, r);
}

#define COND_A "\"visibility\":[{\"condition\":\"state\",\"entity\":\"sun.sun\",\"state\":\"up\"}]"
static void visible_flows_up(void)
{
    grid_rect_t r[LAYOUT_MAX_CARDS];
    const char *sec = "[" SEC("{\"type\":\"tile\",\"entity\":\"sensor.a\"," COND_A "}," TILE("sensor.b") "," TILE("sensor.c")) "]";
    assert(parse_sections(sec) == 1);
    assert(place_page(&P, 320, 480, r) == 3 && r[1].x1 == 164);
    assert(layout_visible(&l, 0) == 1);
    assert(P.ncards == 2 && P.cards[0].first == 0 && !strcmp(P.items[0].entity, "sensor.b") && ranges_ok(&P));
    assert(place_page(&P, 320, 480, r) == 2 && r[0].x1 == 0);
    /* 7 full-width rows in portrait (6): the 7th is cut off until one above it is hidden */
    char buf[2048] = "[{\"type\":\"grid\",\"cards\":[{\"type\":\"tile\",\"entity\":\"sensor.h\",\"grid_options\":{\"columns\":12}," COND_A "}";
    for (int i = 0; i < 6; i++) snprintf(buf + strlen(buf), sizeof buf - strlen(buf), ",{\"type\":\"tile\",\"entity\":\"sensor.t%d\",\"grid_options\":{\"columns\":12}}", i);
    strcat(buf, "]}]");
    assert(parse_sections(buf) == 1 && P.ncards == 7 && place_page(&P, 320, 480, r) == 6);
    assert(layout_visible(&l, 0) == 1 && P.ncards == 6 && place_page(&P, 320, 480, r) == 6);
    assert(!strcmp(P.items[5].entity, "sensor.t5"));
    /* everything hidden: the first page stays as it is */
    assert(parse_sections("[" SEC("{\"type\":\"tile\",\"entity\":\"sensor.a\"," COND_A "}") "]") == 1);
    assert(layout_visible(&l, 0) == 1 && P.ncards == 1 && P.count == 1);
}

static void sanitize_rejects_corrupt(void)
{
    const char *sec = "[" SEC(TILE("sensor.a") "," TILE("sensor.b") "," TILE("sensor.c")) "]";
    assert(parse_sections(sec) == 1 && layout_sanitize(&l));
    parse_sections(sec); P.ncards = 17; assert(!layout_sanitize(&l) && l.count == 0);
    parse_sections(sec); P.cards[0].first = 1; assert(!layout_sanitize(&l));
    parse_sections(sec); P.cards[1].first = 0; assert(!layout_sanitize(&l));
    parse_sections(sec); P.cards[2].n = 2; assert(!layout_sanitize(&l));
    parse_sections(sec); P.span = 0; assert(!layout_sanitize(&l));
    parse_sections(sec); P.cards[0].cols = 0; P.cards[1].cols = 40; P.cards[2].rows = 0;
    assert(layout_sanitize(&l) && P.cards[0].cols == 1 && P.cards[1].cols == 12 && P.cards[2].rows == 1);
}

static void hash_includes_cards(void)
{
    assert(parse_sections("[" SEC(TILE("sensor.a")) "]") == 1);
    uint32_t h = layout_hash(&l);
    P.cards[0].cols = 12;
    assert(layout_hash(&l) != h);
}


static void heading_only_page_dropped(void)
{
    /* filtered: only the later heading would be left */
    assert(parse_sections("[" SEC(TILE("sensor.a")) "," SEC(TILE("sensor.x") "," HEAD("Lights") "," TILE("sensor.b")) "]") == 2);
    assert(layout_filter(&l, reject_b, "sensor.b") == 2);   /* sensor.x still there */
    assert(parse_sections("[" SEC(TILE("sensor.a")) "," SEC("{\"type\":\"markdown\"}," HEAD("Lights") "," TILE("sensor.b")) "]") == 2);
    assert(layout_filter(&l, reject_b, "sensor.b") == 1 && !strcmp(P.items[0].entity, "sensor.a"));
    /* parsed: an unsupported card and a heading only */
    assert(parse_sections("[" SEC(TILE("sensor.a")) "," SEC("{\"type\":\"markdown\"}," HEAD("Lights")) "]") == 1);
    /* hidden: the cards under the heading are all hidden */
    assert(parse_sections("[" SEC(TILE("sensor.a")) "," SEC("{\"type\":\"markdown\"}," HEAD("Lights") ","
        "{\"type\":\"tile\",\"entity\":\"sensor.b\"," COND_A "}") "]") == 2);
    assert(layout_visible(&l, 0) == 1 && !strcmp(P.items[0].entity, "sensor.a"));
}

int main(void)
{
    defaults();
    grid_options();
    grid_options_garbage();
    layout_options_converted();
    column_span();
    heading_first_is_title();
    heading_later_is_row();
    heading_empty_skipped();
    unsupported_keeps_spot();
    conditional_spot_keeps_cond();
    item_cap_keeps_ranges();
    filter_keeps_spot();
    filter_partial_card();
    only_empty_spots_page_dropped();
    visible_flows_up();
    sanitize_rejects_corrupt();
    hash_includes_cards();
    heading_only_page_dropped();
    puts("layout_grid: ok");
    return 0;
}
