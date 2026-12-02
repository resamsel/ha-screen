#pragma once
/* Streaming filter for a frontend/get_themes reply, which arrives in pieces and can be larger
 * than the free RAM (HA lists every theme, and a theme alone can have hundreds of variables).
 * Of the first object under a "themes" key it keeps only the themes named in names[], and of
 * those (and their modes.dark / modes.light) only the variables in fields[]; everything outside
 * "themes" is copied as it is. */
#include <stdbool.h>
#include <stddef.h>

#define JSON_KEEP_NAMES   2
#define JSON_KEEP_NAME    64
#define JSON_KEEP_FIELDS  24
#define JSON_KEEP_DEPTH   16

typedef struct {
    unsigned char kind;      /* what its members are (json_keep.c) */
    bool arr, dropped;
    unsigned char member;    /* filtered object: 0 before a key, 1 in it, 2 after it, 3 in the value */
    bool keep_member, any;
} json_keep_frame_t;

typedef struct {
    char names[JSON_KEEP_NAMES][JSON_KEEP_NAME];
    char fields[JSON_KEEP_FIELDS][JSON_KEEP_NAME];
    int nfields;
    char *out;               /* filtered message so far (malloc'd, NUL-terminated) */
    size_t len, cap;
    bool failed;             /* out of memory: the message is lost */
    json_keep_frame_t st[JSON_KEEP_DEPTH];
    int depth;               /* frames in st[]; deeper ones are only counted */
    int deep;
    bool in_str, esc, themes_seen;
    char last[JSON_KEEP_NAME];   /* the last string, for "themes" and member names */
    size_t last_len;
    bool last_long;
} json_keep_t;

/* names: up to JSON_KEEP_NAMES themes, NULL or "" for unused (none: no theme is kept) */
void json_keep_init(json_keep_t *k, const char *const names[JSON_KEEP_NAMES]);
/* a variable to keep in the kept themes; false when the list is full */
bool json_keep_field(json_keep_t *k, const char *field);
/* false when out of memory (the message is then lost) */
bool json_keep_feed(json_keep_t *k, const char *data, size_t n);
/* the filtered message (caller frees), or NULL */
char *json_keep_take(json_keep_t *k);
/* frees the message and starts over for the next one, with the same names and fields */
void json_keep_reset(json_keep_t *k);
void json_keep_free(json_keep_t *k);
