/* Host tests for main/json_keep.c. Build/run: see test/run.sh */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "json_keep.h"

static const char *F[] = {"primary-color", "accent-color", NULL};

static void setup(json_keep_t *k, const char *a, const char *b)
{
    const char *names[JSON_KEEP_NAMES] = {a, b};
    json_keep_init(k, names);
    for (int i = 0; F[i]; i++) assert(json_keep_field(k, F[i]));
}

/* the message fed in pieces of `step` bytes */
static char *run(const char *msg, const char *a, const char *b, size_t step)
{
    json_keep_t k;
    setup(&k, a, b);
    size_t n = strlen(msg);
    for (size_t i = 0; i < n; i += step) assert(json_keep_feed(&k, msg + i, i + step > n ? n - i : step));
    return json_keep_take(&k);
}

static void check(const char *msg, const char *a, const char *b, const char *want)
{
    for (size_t step = 1; step <= strlen(msg); step++) {
        char *got = run(msg, a, b, step);
        if (!got || strcmp(got, want)) {
            printf("step %zu\n got  %s\n want %s\n", step, got ? got : "(null)", want);
            assert(0);
        }
        free(got);
    }
}

#define HEAD "{\"id\":3,\"type\":\"result\",\"success\":true,\"result\":{\"themes\":{"
#define TAIL "},\"default_theme\":\"Ocean Blue\",\"default_dark_theme\":null}}"

int main(void)
{
    const char *m = HEAD
        "\"A\":{\"x\":\"}{\\\"\",\"primary-color\":\"#111\",\"modes\":{\"dark\":{\"p\":\"#111\"}}}, "
        "\"Ocean Blue\":{\"primary-color\" : \"#0077be\",\"l\":[1,{\"q\":2}],\"rgb-x\":\"1, 2, 3\","
        "  \"accent-color\":\"var(--primary-color)\",\"card-mod-theme\":\"Ocean Blue\","
        "  \"modes\":{\"dark\":{\"primary-color\":\"#000\",\"other\":\"#fff\"},\"light\":{},\"auto\":{\"primary-color\":\"#1\"}}},"
        "\"Z\":{\"primary-color\":\"#222\"},\"S\":\"scalar\",\"N\":null"
        TAIL;
    /* one theme, only its fields and modes; everything outside "themes" as it is */
    check(m, "Ocean Blue", NULL, HEAD
          "\"Ocean Blue\":{\"primary-color\":\"#0077be\",\"accent-color\":\"var(--primary-color)\","
          "\"modes\":{\"dark\":{\"primary-color\":\"#000\"},\"light\":{}}}" TAIL);
    /* two, in their order; nested objects and braces in strings in a theme */
    check(m, "Z", "A", HEAD
          "\"A\":{\"primary-color\":\"#111\",\"modes\":{\"dark\":{}}},\"Z\":{\"primary-color\":\"#222\"}" TAIL);
    /* a theme that isn't an object */
    check(m, "S", "N", HEAD "\"S\":\"scalar\",\"N\":null" TAIL);
    /* none: only the defaults are left, to learn which to ask for */
    check(m, NULL, NULL, HEAD TAIL);
    /* "themes" as a string value or inside a theme isn't the list */
    check("{\"a\":\"themes\",\"themes\":{\"x\":{\"themes\":{\"y\":1},\"primary-color\":\"#1\"},\"y\":2}}", "x", NULL,
          "{\"a\":\"themes\",\"themes\":{\"x\":{\"primary-color\":\"#1\"}}}");
    check("{\"themes\":{}}", "x", NULL, "{\"themes\":{}}");
    /* reset: the same names and fields for the next message */
    {
        json_keep_t k;
        setup(&k, "x", NULL);
        const char *one = "{\"themes\":{\"y\":1,\"x\":{\"primary-color\":\"#1\",\"b\":2}}}";
        assert(json_keep_feed(&k, one, strlen(one)));
        json_keep_reset(&k);
        assert(json_keep_feed(&k, one, strlen(one)));
        char *o = json_keep_take(&k);
        assert(o && !strcmp(o, "{\"themes\":{\"x\":{\"primary-color\":\"#1\"}}}"));
        free(o);
        json_keep_free(&k);
    }
    /* fields: no duplicates, a full list says so */
    {
        json_keep_t k;
        json_keep_init(&k, NULL);
        char f[16];
        for (int i = 0; i < JSON_KEEP_FIELDS; i++) { snprintf(f, sizeof(f), "f%d", i); assert(json_keep_field(&k, f)); }
        assert(json_keep_field(&k, "f0") && !json_keep_field(&k, "new"));
    }
    /* deeper than the frame stack: still balanced */
    {
        char deep[200] = "{\"themes\":{\"x\":{\"primary-color\":";
        for (int i = 0; i < 20; i++) strcat(deep, "[");
        for (int i = 0; i < 20; i++) strcat(deep, "]");
        strcat(deep, "}}}");
        char want[200] = "{\"themes\":{\"x\":{\"primary-color\":";
        for (int i = 0; i < 20; i++) strcat(want, "[");
        for (int i = 0; i < 20; i++) strcat(want, "]");
        strcat(want, "}}}");
        check(deep, "x", NULL, want);
    }
    puts("json_keep ok");
    return 0;
}
