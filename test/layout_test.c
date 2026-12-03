/* Host tests for main/layout.c. Build/run: see test/run.sh */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "layout.h"

static char *read_file(const char *p)
{
    FILE *f = fopen(p, "rb");
    assert(f);
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    rewind(f);
    char *b = malloc(n + 1);
    assert(fread(b, 1, n, f) == (size_t)n);
    b[n] = 0;
    fclose(f);
    return b;
}

/* wraps sections JSON into a bare dashboard config with view "main" */
static int parse_sections(const char *sections, ha_layout_t *l)
{
    static char buf[16384];
    snprintf(buf, sizeof(buf), "{\"views\":[{\"path\":\"main\",\"type\":\"sections\",\"sections\":%s}]}", sections);
    return layout_parse(buf, "main", l);
}

#define TILE(e) "{\"type\":\"tile\",\"entity\":\"" e "\"}"
#define HEAD(t) "{\"type\":\"heading\",\"heading\":\"" t "\"}"
#define GRAPH(e) "{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"" e "\"}"
#define BTN(e) "{\"type\":\"button\",\"entity\":\"" e "\"}"
#define SEC(...) "{\"type\":\"grid\",\"cards\":[" __VA_ARGS__ "]}"

static void test_waveshare_layout_unchanged(void)
{
    assert(sizeof(ha_layout_t) == 14036 && LAYOUT_MAX_ROWS == 4);
}

static void test_view_theme(void)
{
    ha_layout_t l;
    assert(layout_parse("{\"views\":[{\"path\":\"main\",\"theme\":\"Ocean\",\"sections\":[" SEC(TILE("sensor.a")) "]}]}", "main", &l) == 1);
    assert(!strcmp(l.theme, "Ocean"));
    assert(layout_parse("{\"views\":[{\"path\":\"main\",\"theme\":\"Backend-selected\",\"sections\":[" SEC(TILE("sensor.a")) "]}]}", "main", &l) == 1);
    assert(!l.theme[0]);
}

static void test_fixture(void)
{
    ha_layout_t l;
    char *j = read_file("test/fixtures/dashboard.json");
    assert(layout_parse(j, "main", &l) == 5);
    assert(l.count == 5);
    assert(l.pages[0].kind == LAYOUT_VALUES);
    assert(!strcmp(l.pages[0].title, "Temperatur"));
    assert(l.pages[0].count == 3);
    assert(!strcmp(l.pages[0].items[0].entity, "sensor.temperature_og"));
    assert(!strcmp(l.pages[0].items[0].name, ""));
    assert(l.pages[2].kind == LAYOUT_GRAPH);
    assert(!strcmp(l.pages[2].title, "Paketverlust"));
    assert(l.pages[2].count == 1);
    assert(l.pages[2].items[0].hours == 24);
    assert(!strcmp(l.pages[4].title, "New section"));
    assert(!strcmp(l.pages[4].items[0].entity, "sensor.fritz_box_7590_ax_download_geschwindigkeit"));
    free(j);
}

static void test_name(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"tile\",\"entity\":\"sensor.a\",\"name\":{\"type\":\"device\"}}" ","
                                  "{\"type\":\"tile\",\"entity\":\"sensor.b\",\"name\":\"Ping\"}" ","
                                  "{\"type\":\"tile\",\"entity\":\"sensor.c\",\"name\":[{\"type\":\"floor\"},{\"type\":\"text\",\"text\":\"x\"},{\"type\":\"entity\"},7]}" ","
                                  "{\"type\":\"tile\",\"entity\":\"sensor.d\",\"name\":{\"type\":\"text\",\"text\":\"Hi\"}}") "]", &l) == 1);
    assert(!strcmp(l.pages[0].items[0].name, ""));
    assert(!strcmp(l.pages[0].items[0].name_type, "device"));
    assert(!strcmp(l.pages[0].items[1].name, "Ping"));
    assert(!strcmp(l.pages[0].items[1].name_type, ""));
    assert(!strcmp(l.pages[0].items[2].name_type, "floor|text:x|entity"));
    assert(!strcmp(l.pages[0].items[3].name, "Hi"));
    assert(!strcmp(l.pages[0].items[3].name_type, ""));
}

static void test_name_template(void)
{
    layout_item_t it = { .entity = "sensor.a", .name_type = "floor" };
    char t[1024];
    assert(layout_name_template(&it, t, sizeof(t)));
    assert(strstr(t, "floor_name('sensor.a')"));
    strcpy(it.name_type, "area|device");
    assert(layout_name_template(&it, t, sizeof(t)));
    assert(strstr(t, "area_name('sensor.a')") && strstr(t, "device_attr('sensor.a', 'name')"));
    strcpy(it.name_type, "entity");
    assert(layout_name_template(&it, t, sizeof(t)));
    assert(strstr(t, "friendly_name"));
    strcpy(it.name_type, "text:Hallo");
    assert(layout_name_template(&it, t, sizeof(t)) && strstr(t, "Hallo"));
    strcpy(it.name_type, "bogus");
    assert(!layout_name_template(&it, t, sizeof(t)));   /* nothing known: no template */
    strcpy(it.name_type, "");
    assert(!layout_name_template(&it, t, sizeof(t)));
}

static void test_hours(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"sensor.a\",\"hours_to_show\":6}")
                          "," SEC("{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"sensor.a\",\"hours_to_show\":0}")
                          "," SEC("{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"sensor.a\",\"hours_to_show\":\"x\"}")
                          "," SEC("{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"sensor.a\",\"hours_to_show\":500}") "]", &l) == 4);
    assert(l.pages[0].items[0].hours == 6);
    assert(l.pages[1].items[0].hours == 24);
    assert(l.pages[2].items[0].hours == 24);
    assert(l.pages[3].items[0].hours == 168);
}

static void test_skips_unknown(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"markdown\",\"content\":\"hi\"}") "]", &l) == 0);
    assert(parse_sections("[{\"type\":\"weird\",\"cards\":[" TILE("sensor.a") "]}," SEC(TILE("sensor.b")) "]", &l) == 1);
    assert(!strcmp(l.pages[0].items[0].entity, "sensor.b"));
    assert(parse_sections("[" SEC("{\"type\":\"tile\"}" "," "{\"type\":\"tile\",\"entity\":5}" "," TILE("sensor.c")) "]", &l) == 1);
    assert(l.pages[0].count == 1);
    assert(parse_sections("5", &l) == 0);
    assert(parse_sections("[5,\"x\",null,{\"cards\":7}]", &l) == 0);
}

static void test_no_heading(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC(TILE("sensor.a")) "]", &l) == 1);
    assert(!strcmp(l.pages[0].title, ""));
}

static void test_graph_first_wins(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC(GRAPH("sensor.g") "," TILE("sensor.t")) "]", &l) == 1);
    assert(l.pages[0].kind == LAYOUT_GRAPH);
    assert(l.pages[0].count == 2);   /* mixed: both cards, each with its own kind */
    assert(l.pages[0].items[0].kind == LAYOUT_GRAPH && l.pages[0].items[1].kind == LAYOUT_VALUES);
    assert(!strcmp(l.pages[0].items[0].entity, "sensor.g"));
    assert(parse_sections("[" SEC("{\"type\":\"sensor\",\"entity\":\"sensor.s\"}") "]", &l) == 0);
}

static void test_several_graphs(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC(HEAD("Netz") "," GRAPH("sensor.a") "," TILE("sensor.t") ","
                                  "{\"type\":\"sensor\",\"graph\":\"line\",\"entity\":\"sensor.b\",\"hours_to_show\":6}") "]", &l) == 1);
    assert(l.pages[0].kind == LAYOUT_GRAPH && l.pages[0].count == 3);
    assert(!strcmp(l.pages[0].items[2].entity, "sensor.b"));
    assert(l.pages[0].items[0].hours == 24 && l.pages[0].items[2].hours == 6);
    assert(l.pages[0].items[1].kind == LAYOUT_VALUES && l.pages[0].items[1].hours == 0);
}

static void test_limits(void)
{
    ha_layout_t l;
    const char *s = SEC(TILE("sensor.a"));
    char buf[4096] = "[";
    for (int i = 0; i < 14; i++) { strcat(buf, s); if (i < 13) strcat(buf, ","); }
    strcat(buf, "]");
    assert(parse_sections(buf, &l) == 12);   /* 14 sections, limit 12 */
    assert(parse_sections("[" SEC(TILE("sensor.1") "," TILE("sensor.2") "," TILE("sensor.3") "," TILE("sensor.4") ","
                                  TILE("sensor.5") "," TILE("sensor.6")) "]", &l) == 1);
    assert(l.pages[0].count == 4);
}

static void test_bad_input(void)
{
    ha_layout_t l;
    assert(layout_parse("", "main", &l) == 0);
    assert(layout_parse("{", "main", &l) == 0);
    assert(layout_parse("null", "main", &l) == 0);
    assert(layout_parse(NULL, "main", &l) == 0);
    assert(layout_parse("{\"views\":[{\"path\":\"other\",\"sections\":[" SEC(TILE("sensor.a")) "]}]}", "main", &l) == 0);
    assert(l.count == 0);
    {   /* view list: title or path, index for a view without path; missing view = first */
        layout_view_t v[LAYOUT_MAX_VIEWS];
        int nv;
        char ch[32];
        const char *j = "{\"views\":[{\"path\":\"a\",\"title\":\"Home\",\"sections\":[" SEC(TILE("sensor.a")) "]},"
                        "{\"sections\":[" SEC(TILE("sensor.b")) "," SEC(TILE("sensor.c")) "]}]}";
        assert(layout_parse_views(j, "", &l, v, LAYOUT_MAX_VIEWS, &nv, ch) == 1);
        assert(nv == 2 && !strcmp(v[0].title, "Home") && !strcmp(v[1].path, "1") && !strcmp(ch, "a"));
        assert(layout_parse_views(j, "1", &l, v, LAYOUT_MAX_VIEWS, &nv, ch) == 2 && !strcmp(ch, "1"));
        assert(layout_parse_views(j, "gone", &l, v, LAYOUT_MAX_VIEWS, &nv, ch) == 1 && !strcmp(ch, "a"));
    }
}

static void test_hash(void)
{
    ha_layout_t a, b;
    parse_sections("[" SEC(HEAD("T") "," TILE("sensor.a")) "]", &a);
    parse_sections("[" SEC(HEAD("T") "," TILE("sensor.a")) "]", &b);
    assert(layout_hash(&a) == layout_hash(&b));
    parse_sections("[" SEC(HEAD("T") "," TILE("sensor.b")) "]", &b);
    assert(layout_hash(&a) != layout_hash(&b));
}

static bool keep_not_x(const char *entity, layout_kind_t kind, void *ctx)
{
    (void)ctx;
    (void)kind;
    return strcmp(entity, "sensor.x") != 0;
}

static void test_filter(void)
{
    ha_layout_t l;
    parse_sections("[" SEC(TILE("sensor.a") "," TILE("sensor.x") "," TILE("sensor.b")) "," SEC(GRAPH("sensor.x"))
                   "," SEC(GRAPH("sensor.g")) "]", &l);
    assert(layout_filter(&l, keep_not_x, NULL) == 2);
    assert(l.count == 2);
    assert(l.pages[0].count == 2);
    assert(!strcmp(l.pages[0].items[1].entity, "sensor.b"));
    assert(!strcmp(l.pages[1].items[0].entity, "sensor.g"));
}

static void test_sanitize(void)
{
    ha_layout_t l;
    parse_sections("[" SEC(GRAPH("sensor.g")) "," SEC(TILE("sensor.a")) "]", &l);
    uint32_t before = layout_hash(&l);
    assert(layout_sanitize(&l));
    assert(layout_hash(&l) == before);   /* a valid layout comes back unchanged (cache hit) */
    l.pages[0].items[0].hours = 0;
    l.pages[1].kind = 7;
    assert(layout_sanitize(&l));
    assert(l.pages[0].items[0].hours == LAYOUT_HOURS_DEFAULT);
    assert(l.pages[1].kind == LAYOUT_VALUES);
    l.pages[0].items[0].hours = 9999;
    assert(layout_sanitize(&l) && l.pages[0].items[0].hours == LAYOUT_HOURS_MAX);
    l.pages[1].count = 9;
    assert(!layout_sanitize(&l) && l.count == 0);
    l.count = 42;
    assert(!layout_sanitize(&l));
}

static void test_buttons(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC(HEAD("Knöpfe") "," BTN("switch.a") "," TILE("sensor.t") ","
                                  "{\"type\":\"button\",\"entity\":\"script.s\",\"tap_action\":{\"action\":\"more-info\"}}" ","
                                  "{\"type\":\"button\",\"entity\":\"scene.x\",\"tap_action\":{\"action\":\"toggle\"}}" ","
                                  "{\"type\":\"button\"}") "]", &l) == 1);
    assert(l.pages[0].kind == LAYOUT_BUTTONS);
    assert(l.pages[0].count == 4);                       /* entity-less button skipped */
    assert(!strcmp(l.pages[0].items[0].entity, "switch.a"));
    assert(l.pages[0].items[0].action == LAYOUT_ACT_TOGGLE);
    assert(l.pages[0].items[1].kind == LAYOUT_VALUES);   /* the tile stays, as its own block */
    assert(l.pages[0].items[2].action == LAYOUT_ACT_NONE);
    assert(l.pages[0].items[3].action == LAYOUT_ACT_TOGGLE);
    assert(parse_sections("[" SEC(TILE("sensor.t") "," BTN("switch.a")) "]", &l) == 1);
    assert(l.pages[0].kind == LAYOUT_VALUES && l.pages[0].count == 2 && l.pages[0].items[1].kind == LAYOUT_BUTTONS);
    /* sanitize keeps button pages */
    parse_sections("[" SEC(BTN("switch.a")) "]", &l);
    uint32_t h = layout_hash(&l);
    assert(layout_sanitize(&l) && layout_hash(&l) == h && l.pages[0].kind == LAYOUT_BUTTONS);
}

static layout_kind_t s_seen_kind;
static bool keep_record(const char *entity, layout_kind_t kind, void *ctx)
{
    (void)entity; (void)ctx;
    s_seen_kind = kind;
    return true;
}

static void test_filter_kind(void)
{
    ha_layout_t l;
    parse_sections("[" SEC(BTN("switch.a")) "]", &l);
    layout_filter(&l, keep_record, NULL);
    assert(s_seen_kind == LAYOUT_BUTTONS);
}

static void test_clock(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC(HEAD("Zeit") "," "{\"type\":\"clock\",\"clock_size\":\"large\",\"show_seconds\":true,\"time_format\":\"12\"}" ","
                                  TILE("sensor.t")) "," SEC("{\"type\":\"clock\"}") "]", &l) == 2);
    assert(l.pages[0].kind == LAYOUT_CLOCK && l.pages[0].count == 2);   /* clock + tile */
    assert(l.pages[0].items[0].kind == LAYOUT_CLOCK && l.pages[0].items[1].kind == LAYOUT_VALUES);
    assert(!strcmp(l.pages[0].title, "Zeit"));
    assert(l.pages[0].items[0].flags == (LAYOUT_CLOCK_SECONDS | LAYOUT_CLOCK_12H | LAYOUT_CLOCK_LARGE));
    assert(l.pages[0].items[0].entity[0] == 0);
    assert(l.pages[1].kind == LAYOUT_CLOCK && l.pages[1].items[0].flags == 0);
    assert(parse_sections("[" SEC("{\"type\":\"clock\",\"clock_size\":\"large\",\"no_background\":true,\"time_zone\":\"Europe/London\"}")
                          "," SEC("{\"type\":\"clock\",\"clock_size\":\"medium\"}") "]", &l) == 2);
    assert((l.pages[0].items[0].flags & LAYOUT_CLOCK_SIZE) == LAYOUT_CLOCK_LARGE);
    assert(l.pages[0].items[0].flags & LAYOUT_CLOCK_NO_BG);
    assert(!strcmp(l.pages[0].items[0].entity, "Europe/London"));   /* clock: time zone */
    assert((l.pages[1].items[0].flags & LAYOUT_CLOCK_SIZE) == LAYOUT_CLOCK_MEDIUM);
    assert(!(l.pages[1].items[0].flags & LAYOUT_CLOCK_NO_BG) && !l.pages[1].items[0].entity[0]);
    /* filter never drops a clock (no entity to check) */
    assert(layout_filter(&l, keep_not_x, NULL) == 2);
    uint32_t h = layout_hash(&l);
    assert(layout_sanitize(&l) && layout_hash(&l) == h);
}

static void test_picture(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"picture-entity\",\"entity\":\"camera.door\"}" ","
                                  "{\"type\":\"picture-entity\",\"entity\":\"image.map\",\"show_name\":false,\"name\":\"Map\"}" ","
                                  "{\"type\":\"picture-entity\"}") "]", &l) == 1);
    assert(l.pages[0].kind == LAYOUT_PICTURE && l.pages[0].count == 2);   /* no entity: skipped */
    assert(!strcmp(l.pages[0].items[0].entity, "camera.door") && l.pages[0].items[0].flags == 0);
    assert(l.pages[0].items[1].flags == LAYOUT_PIC_NO_NAME && !strcmp(l.pages[0].items[1].name, "Map"));
    uint32_t h = layout_hash(&l);
    assert(layout_sanitize(&l) && layout_hash(&l) == h);
    assert(parse_sections("[" SEC("{\"type\":\"picture-entity\",\"entity\":\"camera.a\",\"fit_mode\":\"cover\"}" ","
                                  "{\"type\":\"picture-entity\",\"entity\":\"camera.b\",\"fit_mode\":\"fill\"}" ","
                                  "{\"type\":\"picture-entity\",\"entity\":\"camera.c\",\"fit_mode\":\"contain\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].flags == LAYOUT_PIC_COVER && l.pages[0].items[1].flags == LAYOUT_PIC_FILL && !l.pages[0].items[2].flags);
    /* UI editor stores the image as a media selector */
    ha_layout_t m;
    assert(parse_sections("[" SEC("{\"type\":\"picture-entity\",\"entity\":\"switch.a\",\"image\":{\"media_content_id\":\"https://x/a.png\"}}" ","
                                  "{\"type\":\"picture-entity\",\"entity\":\"switch.b\",\"image\":{\"media_content_id\":\"media-source://image/image.map\"}}") "]", &m) == 1);
    assert(!strcmp(m.images[m.pages[0].items[0].image - 1], "https://x/a.png"));
    assert(!strcmp(m.images[m.pages[0].items[1].image - 1], "image.map"));
    l.pages[0].items[2].flags = 0xFF;
    layout_sanitize(&l);
    assert(l.pages[0].items[2].flags == LAYOUT_PIC_FLAGS);
    /* own picture source: image URL or camera_image (preferred), shared between cards */
    assert(parse_sections("[" SEC("{\"type\":\"picture-entity\",\"entity\":\"switch.a\",\"image\":\"/local/a.png\"}" ","
                                  "{\"type\":\"picture-entity\",\"entity\":\"switch.b\",\"image\":\"/local/x.png\",\"camera_image\":\"camera.c\"}" ","
                                  "{\"type\":\"picture-entity\",\"entity\":\"switch.c\",\"image\":\"/local/a.png\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].image == 1 && !strcmp(l.images[0], "/local/a.png"));
    assert(l.pages[0].items[1].image == 2 && !strcmp(l.images[1], "camera.c"));
    assert(l.pages[0].items[2].image == 1 && !l.images[2][0]);
    s_seen_kind = -1;
    layout_filter(&l, keep_record, NULL);
    assert(s_seen_kind == LAYOUT_VALUES);   /* entity only has to exist */
    assert(layout_sanitize(&l) && l.pages[0].items[1].image == 2);
    l.pages[0].items[0].image = 9;
    assert(layout_sanitize(&l) && l.pages[0].items[0].image == 0);
    l.pages[0].items[0].flags = 0xFF;
    assert(layout_sanitize(&l) && l.pages[0].items[0].flags == LAYOUT_PIC_FLAGS);
}

static void test_icons(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"tile\",\"entity\":\"sensor.a\",\"icon\":\"mdi:fire\"}" ","
                                  "{\"type\":\"button\",\"entity\":\"switch.b\",\"show_icon\":false,\"icon\":\"mdi:fire\"}" ","
                                  "{\"type\":\"tile\",\"entity\":\"sensor.c\"}") "]", &l) == 1);
    assert(!strcmp(l.pages[0].items[0].icon, "mdi:fire"));
    assert(!strcmp(l.pages[0].items[1].icon, "-"));
    assert(!l.pages[0].items[2].icon[0]);
}

static void test_heading_icon(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"heading\",\"heading\":\"Wetter\",\"icon\":\"mdi:weather-cloudy\"}" ","
                                  "{\"type\":\"tile\",\"entity\":\"sensor.a\"}") "]", &l) == 1);
    assert(!strcmp(l.pages[0].title, "Wetter") && !strcmp(l.pages[0].title_icon, "mdi:weather-cloudy"));
}

static void test_new_cards(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"entity\",\"entity\":\"sensor.a\"}" ","
                                  "{\"type\":\"gauge\",\"entity\":\"sensor.b\",\"min\":-10,\"max\":40,\"severity\":{\"green\":0,\"yellow\":25,\"red\":30}}" ","
                                  "{\"type\":\"gauge\",\"entity\":\"sensor.c\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].kind == LAYOUT_VALUES);
    assert(l.pages[0].items[1].kind == LAYOUT_GAUGE && l.pages[0].items[1].min == -10 && l.pages[0].items[1].max == 40);
    assert(l.pages[0].items[1].sev[0] == 0 && l.pages[0].items[1].sev[1] == 25 && l.pages[0].items[1].sev[2] == 30);
    assert(l.pages[0].items[2].min == 0 && l.pages[0].items[2].max == 100 && isnan(l.pages[0].items[2].sev[0]));
    assert(parse_sections("[" SEC("{\"type\":\"glance\",\"show_state\":false,\"entities\":[\"light.a\","
                                  "{\"entity\":\"switch.b\",\"name\":\"Bee\",\"icon\":\"mdi:bee\"},\"sensor.c\",\"sensor.d\",\"sensor.e\"]}") "]", &l) == 1);
    assert(l.pages[0].count == LAYOUT_MAX_ROWS && l.pages[0].items[0].kind == LAYOUT_GLANCE);
    assert(!strcmp(l.pages[0].items[1].entity, "switch.b") && !strcmp(l.pages[0].items[1].name, "Bee") && !strcmp(l.pages[0].items[1].icon, "mdi:bee"));
    assert(l.pages[0].items[0].flags == LAYOUT_GLANCE_NO_STATE);
    assert(layout_sanitize(&l) && l.pages[0].items[0].flags == LAYOUT_GLANCE_NO_STATE);
}

static bool keep_none(const char *entity, layout_kind_t kind, void *ctx) { (void)entity; (void)kind; (void)ctx; return false; }

/* entities card: one row per entity, other row types skipped, title as section heading */
static void test_entities(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"entities\",\"title\":\"Living\",\"entities\":[\"light.a\","
                                  "{\"type\":\"divider\"},{\"entity\":\"sensor.b\",\"name\":\"Bee\",\"icon\":\"mdi:bee\"}]}") "]", &l) == 1);
    assert(l.pages[0].count == 2 && l.pages[0].kind == LAYOUT_ENTITIES && l.pages[0].items[1].kind == LAYOUT_ENTITIES);
    assert(!strcmp(l.pages[0].title, "Living") && !strcmp(l.pages[0].items[0].entity, "light.a"));
    assert(!strcmp(l.pages[0].items[1].name, "Bee") && !strcmp(l.pages[0].items[1].icon, "mdi:bee"));
    assert(layout_sanitize(&l) && l.pages[0].items[1].kind == LAYOUT_ENTITIES);
    assert(parse_sections("[" SEC("{\"type\":\"entities\",\"entities\":[{\"type\":\"section\"}]}") "]", &l) == 0);
    assert(parse_sections("[" SEC("{\"type\":\"thermostat\",\"entity\":\"climate.x\",\"name\":\"Bad\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].kind == LAYOUT_THERMOSTAT && !strcmp(l.pages[0].items[0].name, "Bad"));
    assert(layout_sanitize(&l) && l.pages[0].items[0].kind == LAYOUT_THERMOSTAT);
    assert(parse_sections("[" SEC("{\"type\":\"media-control\",\"entity\":\"media_player.x\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].kind == LAYOUT_MEDIA && layout_sanitize(&l) && l.pages[0].items[0].kind == LAYOUT_MEDIA);
    assert(parse_sections("[" SEC("{\"type\":\"light\",\"entity\":\"light.x\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].kind == LAYOUT_LIGHT && layout_sanitize(&l) && l.pages[0].items[0].kind == LAYOUT_LIGHT);
    assert(parse_sections("[" SEC("{\"type\":\"todo-list\",\"entity\":\"todo.shopping_list\",\"title\":\"Shopping\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].kind == LAYOUT_TODO && !strcmp(l.pages[0].items[0].name, "Shopping"));
    assert(layout_sanitize(&l) && l.pages[0].items[0].kind == LAYOUT_TODO);
    /* alarm-panel (issue #53): HA's default states are home and away */
    assert(parse_sections("[" SEC("{\"type\":\"alarm-panel\",\"entity\":\"alarm_control_panel.house\",\"name\":\"House\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].kind == LAYOUT_ALARM && !strcmp(l.pages[0].items[0].name, "House"));
    assert(l.pages[0].items[0].flags == (LAYOUT_ALARM_HOME | LAYOUT_ALARM_AWAY));
    assert(layout_sanitize(&l) && l.pages[0].items[0].kind == LAYOUT_ALARM && l.pages[0].items[0].flags == 0x03);
    assert(parse_sections("[" SEC("{\"type\":\"alarm-panel\",\"entity\":\"alarm_control_panel.house\","
                                 "\"states\":[\"arm_night\",\"arm_vacation\",\"bogus\"]}") "]", &l) == 1);
    assert(l.pages[0].items[0].flags == (LAYOUT_ALARM_NIGHT | LAYOUT_ALARM_VACATION));
    assert(layout_sanitize(&l) && l.pages[0].items[0].kind == LAYOUT_ALARM);
}

/* picture-glance: an image URL without entity, named by its title (issue #3) */
static void test_picture_glance(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"picture-glance\",\"title\":\"Kitchen\",\"image\":\"https://x/k.png\",\"entities\":[\"sensor.a\"]}") "]", &l) == 1);
    const layout_item_t *it = &l.pages[0].items[0];
    assert(l.pages[0].kind == LAYOUT_PICTURE && it->image == 1 && !strcmp(l.images[0], "https://x/k.png"));
    assert(!it->entity[0] && !strcmp(it->name, "Kitchen") && it->flags == LAYOUT_PIC_COVER);   /* fills the block, as in HA */
    assert(layout_sanitize(&l) && layout_filter(&l, keep_none, NULL) == 1);   /* kept without an entity check */
    assert(parse_sections("[" SEC("{\"type\":\"picture-glance\",\"entities\":[\"sensor.a\"]}") "]", &l) == 0);   /* no image */
}

static void test_calendar(void)
{
    ha_layout_t l;
    /* entities as strings or objects, title as name, one block per card */
    assert(parse_sections("[" SEC("{\"type\":\"calendar\",\"title\":\"Termine\",\"initial_view\":\"listWeek\","
                                  "\"entities\":[\"calendar.family\",{\"entity\":\"calendar.work\"}]}" "," TILE("sensor.t")) "]", &l) == 1);
    const layout_item_t *it = &l.pages[0].items[0];
    assert(l.pages[0].kind == LAYOUT_CALENDAR && l.pages[0].count == 2);
    assert(!strcmp(it->entity, "calendar.family") && !strcmp(it->name, "Termine"));
    assert(it->cal == 1 && !strcmp(l.cals[0], "calendar.family,calendar.work"));
    assert((it->flags & LAYOUT_CAL_SPAN) == LAYOUT_CAL_WEEK);
    uint32_t before = layout_hash(&l);
    assert(layout_sanitize(&l) && layout_hash(&l) == before);   /* cache hit */
    l.pages[0].items[0].flags = 0xFF;
    assert(layout_sanitize(&l) && l.pages[0].items[0].flags == LAYOUT_CAL_FLAGS && l.pages[0].items[0].cal == 1);
    l.pages[0].items[1].cal = 3;   /* only calendars keep an index */
    assert(layout_sanitize(&l) && l.pages[0].items[1].cal == 0);
    /* views from initial_view (none = month, as in HA); two cards get their own lists */
    assert(parse_sections("[" SEC("{\"type\":\"calendar\",\"initial_view\":\"dayGridDay\",\"entities\":[\"calendar.a\"]}" ","
                                  "{\"type\":\"calendar\",\"entities\":[\"calendar.b\"]}") "]", &l) == 1);
    assert(l.pages[0].items[0].flags == LAYOUT_CAL_DAY && l.pages[0].items[1].flags == LAYOUT_CAL_MONTH);
    assert(l.pages[0].items[1].cal == 2 && !strcmp(l.cals[1], "calendar.b"));
    /* no entities: skipped */
    assert(parse_sections("[" SEC("{\"type\":\"calendar\",\"entities\":[]}") "]", &l) == 0);
}

static void test_weather(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"weather-forecast\",\"entity\":\"weather.home\",\"show_forecast\":false}") "]", &l) == 1);
    assert(l.pages[0].kind == LAYOUT_WEATHER && l.pages[0].count == 1 && !strcmp(l.pages[0].items[0].entity, "weather.home"));
    assert(!l.pages[0].items[0].flags);
    l.pages[0].items[0].flags = 0xFF;
    assert(layout_sanitize(&l) && l.pages[0].kind == LAYOUT_WEATHER && l.pages[0].items[0].flags == LAYOUT_WX_FLAGS);
    /* forecast only with show_forecast: true; daily unless forecast_type: hourly */
    assert(parse_sections("[" SEC("{\"type\":\"weather-forecast\",\"entity\":\"weather.home\"}") "]", &l) == 1);
    assert(!l.pages[0].items[0].flags);
    assert(parse_sections("[" SEC("{\"type\":\"weather-forecast\",\"entity\":\"weather.home\",\"show_forecast\":true}") "]", &l) == 1);
    assert(l.pages[0].items[0].flags == LAYOUT_WX_FORECAST);
    assert(parse_sections("[" SEC("{\"type\":\"weather-forecast\",\"entity\":\"weather.home\",\"show_forecast\":true,\"forecast_type\":\"hourly\"}") "]", &l) == 1);
    assert(l.pages[0].items[0].flags == (LAYOUT_WX_FORECAST | LAYOUT_WX_HOURLY));
}

static void test_dashboards(void)
{
    static const char *msg = "{\"id\":2,\"type\":\"result\",\"success\":true,\"result\":["
        "{\"id\":\"a\",\"url_path\":\"esp32-c6-dev\",\"title\":\"ESP32-C6 Dev\",\"icon\":\"mdi:chip\"},"
        "{\"id\":\"b\",\"title\":\"No path\"},"
        "{\"id\":\"c\",\"url_path\":\"health\",\"title\":\"\"},"
        "{\"id\":\"d\",\"url_path\":\"x\",\"title\":\"A title that is far too long for the field\"}]}";
    layout_view_t d[LAYOUT_MAX_VIEWS];
    int cur;
    int n = layout_parse_dashboards(msg, "health", d, LAYOUT_MAX_VIEWS, &cur);
    assert(n == 3);                                    /* the one without url_path is skipped */
    assert(!strcmp(d[0].path, "esp32-c6-dev") && !strcmp(d[0].title, "ESP32-C6 Dev"));
    assert(!strcmp(d[1].title, "health"));            /* empty title: the path */
    assert(cur == 1);
    assert(strlen(d[2].title) == sizeof(d[2].title) - 1);   /* cut, terminated */
    assert(layout_parse_dashboards(msg, "nope", d, LAYOUT_MAX_VIEWS, &cur) == 3 && cur == -1);
    assert(layout_parse_dashboards(msg, NULL, d, 2, &cur) == 2);   /* max */
    assert(layout_parse_dashboards("not json", "", d, 8, &cur) == 0 && cur == -1);
    assert(layout_parse_dashboards(NULL, "", d, 8, &cur) == 0);
    assert(layout_parse_dashboards("{\"result\":{}}", "", d, 8, &cur) == 0);
}

static void test_history_graphs(void)
{
    ha_layout_t l;
    assert(parse_sections("[" SEC("{\"type\":\"history-graph\",\"title\":\"Temps\",\"hours_to_show\":48,"
                                  "\"entities\":[\"sensor.a\",{\"entity\":\"sensor.b\",\"name\":\"Bee\"}]}") "]", &l) == 1);
    assert(l.pages[0].count == 2 && l.pages[0].kind == LAYOUT_GRAPH && !strcmp(l.pages[0].title, "Temps"));
    assert(l.pages[0].items[0].hours == 48 && l.pages[0].items[0].flags == 0 && isnan(l.pages[0].items[0].min));
    assert(!strcmp(l.pages[0].items[1].entity, "sensor.b") && !strcmp(l.pages[0].items[1].name, "Bee"));
    assert(layout_sanitize(&l) && l.pages[0].items[1].hours == 48);
    assert(parse_sections("[" SEC("{\"type\":\"history-graph\",\"entities\":[\"sensor.a\"],\"hours_to_show\":1000}") "]", &l) == 1);
    assert(l.pages[0].items[0].hours == LAYOUT_HOURS_MAX);

    assert(parse_sections("[" SEC("{\"type\":\"statistics-graph\",\"entities\":[\"sensor.e\"],\"period\":\"day\",\"stat_types\":[\"max\",\"min\"],\"days_to_show\":14}") "]", &l) == 1);
    const layout_item_t *it = &l.pages[0].items[0];
    assert(it->kind == LAYOUT_GRAPH && it->hours == 14 * 24);
    assert(it->flags == (LAYOUT_GRAPH_STATS | LAYOUT_GRAPH_DAY | LAYOUT_GRAPH_MAX));
    assert(layout_sanitize(&l) && l.pages[0].items[0].hours == 14 * 24 && l.pages[0].items[0].flags == (LAYOUT_GRAPH_STATS | LAYOUT_GRAPH_DAY | LAYOUT_GRAPH_MAX));
    assert(parse_sections("[" SEC("{\"type\":\"statistics-graph\",\"entities\":[\"sensor.e\"]}") "]", &l) == 1);
    assert(l.pages[0].items[0].hours == 30 * 24 && l.pages[0].items[0].flags == (LAYOUT_GRAPH_STATS | LAYOUT_GRAPH_HOUR | LAYOUT_GRAPH_MEAN));
    assert(parse_sections("[" SEC("{\"type\":\"statistics-graph\",\"entities\":[\"sensor.e\"],\"days_to_show\":365}") "]", &l) == 1);
    assert(l.pages[0].items[0].hours == LAYOUT_STATS_HOURS_MAX);
}

static void test_conditions(void)
{
    ha_layout_t l;
    /* conditional card (old form + state list), card visibility (numeric), section visibility (state_not) */
    assert(parse_sections("["
        SEC(TILE("sensor.a")
            ",{\"type\":\"conditional\",\"conditions\":[{\"entity\":\"sensor.washer\",\"state\":\"done\"}],\"card\":" TILE("sensor.b") "}"
            ",{\"type\":\"tile\",\"entity\":\"sensor.c\",\"visibility\":[{\"condition\":\"numeric_state\",\"entity\":\"sensor.t\",\"above\":20,\"below\":30}]}"
            ",{\"type\":\"conditional\",\"conditions\":[{\"condition\":\"state\",\"entity\":\"sensor.washer\",\"state\":[\"done\",\"idle\"]},{\"condition\":\"screen\",\"media_query\":\"x\"}],\"card\":" TILE("sensor.d") "}")
        "," "{\"type\":\"grid\",\"visibility\":[{\"condition\":\"state\",\"entity\":\"person.me\",\"state_not\":\"home\"}],\"cards\":[" TILE("sensor.e") "]}"
        "]", &l) == 2);
    assert(l.pages[0].count == 4);
    assert(l.pages[0].items[0].cond == 0);
    assert(!strcmp(l.pages[0].items[1].entity, "sensor.b"));
    layout_mask_t washer = l.pages[0].items[1].cond;
    assert(washer == 1);
    assert(l.conds[0].op == LAYOUT_COND_STATE && !strcmp(l.conds[0].entity, "sensor.washer") && !strcmp(l.conds[0].value, "done"));
    assert(l.pages[0].items[2].cond == (2 | 4));   /* above and below: two atoms */
    assert(l.conds[1].op == LAYOUT_COND_ABOVE && l.conds[1].num == 20);
    assert(l.conds[2].op == LAYOUT_COND_BELOW && l.conds[2].num == 30);
    assert(l.pages[0].items[3].cond == 8);         /* screen condition ignored */
    assert(!strcmp(l.conds[3].value, "done|idle"));
    assert(l.pages[1].cond == 16 && l.conds[4].op == LAYOUT_COND_NOT);

    assert(layout_cond_true(&l.conds[0], "done") && !layout_cond_true(&l.conds[0], "running") && !layout_cond_true(&l.conds[0], NULL));
    assert(layout_cond_true(&l.conds[3], "idle") && !layout_cond_true(&l.conds[3], "id"));
    assert(layout_cond_true(&l.conds[1], "20.5") && !layout_cond_true(&l.conds[1], "20") && !layout_cond_true(&l.conds[1], "unavailable"));
    assert(layout_cond_true(&l.conds[2], "29") && !layout_cond_true(&l.conds[2], "31"));
    assert(layout_cond_true(&l.conds[4], "away") && layout_cond_true(&l.conds[4], NULL) && !layout_cond_true(&l.conds[4], "home"));

    ha_layout_t v = l;
    assert(layout_sanitize(&v) && v.pages[0].items[1].cond == 1);   /* masks survive the NVS round trip */
    assert(layout_visible(&v, 0) == 1);            /* nothing holds: page 2 hidden, page 1 only sensor.a */
    assert(v.pages[0].count == 1 && !strcmp(v.pages[0].items[0].entity, "sensor.a"));
    v = l;
    assert(layout_visible(&v, 1 | 2 | 4 | 16) == 2);
    assert(v.pages[0].count == 3 && !strcmp(v.pages[0].items[2].entity, "sensor.c"));
    assert(!strcmp(v.pages[1].items[0].entity, "sensor.e"));

    /* every page hidden: the first is kept whole */
    assert(parse_sections("[" "{\"type\":\"grid\",\"visibility\":[{\"condition\":\"state\",\"entity\":\"x.y\",\"state\":\"on\"}],\"cards\":[" TILE("sensor.a") "]}" "]", &l) == 1);
    assert(layout_visible(&l, 0) == 1 && l.pages[0].count == 1);

    /* identical conditions share an atom; the table running full means always shown */
    char buf[8192] = "[" "{\"type\":\"grid\",\"cards\":[";
    for (int k = 0; k < LAYOUT_MAX_CONDS + 2; k++) {
        char c[200];
        snprintf(c, sizeof(c), "%s{\"type\":\"conditional\",\"conditions\":[{\"entity\":\"sensor.s%d\",\"state\":\"on\"}],\"card\":" TILE("sensor.z") "}", k ? "," : "", k % (LAYOUT_MAX_CONDS + 1));
        strcat(buf, c);
    }
    strcat(buf, "]}]");
    assert(parse_sections(buf, &l) == 1);
    assert(l.conds[LAYOUT_MAX_CONDS - 1].entity[0]);
    assert(sizeof(ha_layout_t) <= 16384);          /* fits the flash cache slot */
}

int main(void)
{
    test_history_graphs();
    test_view_theme();
    test_conditions();
    test_picture();
    test_weather();
    test_picture_glance();
    test_entities();
    test_icons();
    test_heading_icon();
    test_new_cards();
    test_clock();
    test_buttons();
    test_filter_kind();
    test_sanitize();
    test_calendar();
    test_fixture();
    test_waveshare_layout_unchanged();
    test_name();
    test_name_template();
    test_hours();
    test_skips_unknown();
    test_no_heading();
    test_graph_first_wins();
    test_several_graphs();
    test_limits();
    test_bad_input();
    test_hash();
    test_filter();
    test_dashboards();
    puts("all layout tests passed");
    return 0;
}
