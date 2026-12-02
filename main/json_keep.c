#include "json_keep.h"
#include <stdlib.h>
#include <string.h>

/* what an object's members are; PASS: copied as they are */
enum { PASS, THEMES, THEME, MODES, MODE };

void json_keep_init(json_keep_t *k, const char *const names[JSON_KEEP_NAMES])
{
    memset(k, 0, sizeof(*k));
    for (int i = 0; i < JSON_KEEP_NAMES; i++)
        if (names && names[i]) strncpy(k->names[i], names[i], JSON_KEEP_NAME - 1);
}

bool json_keep_field(json_keep_t *k, const char *field)
{
    for (int i = 0; i < k->nfields; i++) if (!strcmp(k->fields[i], field)) return true;
    if (k->nfields >= JSON_KEEP_FIELDS || strlen(field) >= JSON_KEEP_NAME) return false;
    strcpy(k->fields[k->nfields++], field);
    return true;
}

static bool put(json_keep_t *k, const char *s, size_t n)
{
    if (k->failed) return false;
    if (k->len + n + 1 > k->cap) {
        size_t cap = k->cap ? k->cap : 512;
        while (k->len + n + 1 > cap) cap *= 2;
        char *o = realloc(k->out, cap);
        if (!o) { free(k->out); k->out = NULL; k->failed = true; return false; }
        k->out = o;
        k->cap = cap;
    }
    memcpy(k->out + k->len, s, n);
    k->len += n;
    k->out[k->len] = 0;
    return true;
}

static bool in_list(const char (*list)[JSON_KEEP_NAME], int n, const char *s)
{
    for (int i = 0; i < n; i++) if (list[i][0] && !strcmp(list[i], s)) return true;
    return false;
}

/* keep member k->last of an object of this kind? */
static bool wanted(const json_keep_t *k, int kind)
{
    if (k->last_long) return false;
    switch (kind) {
    case THEMES: return in_list(k->names, JSON_KEEP_NAMES, k->last);
    case THEME: return !strcmp(k->last, "modes") || in_list(k->fields, k->nfields, k->last);
    case MODES: return !strcmp(k->last, "dark") || !strcmp(k->last, "light");
    case MODE: return in_list(k->fields, k->nfields, k->last);
    }
    return true;
}

/* the kind of an object that is member k->last's value in an object of this kind */
static int child_kind(const json_keep_t *k, int kind)
{
    switch (kind) {
    case THEMES: return THEME;
    case THEME: return MODES;             /* only "modes" has an object worth filtering */
    case MODES: return MODE;
    }
    return PASS;
}

static json_keep_frame_t *top(json_keep_t *k)
{
    return k->depth && !k->deep ? &k->st[k->depth - 1] : NULL;
}

/* is what comes now (not a member name) dropped? */
static bool dropping(json_keep_t *k)
{
    if (k->deep) return k->st[k->depth - 1].dropped;
    json_keep_frame_t *f = top(k);
    if (!f) return false;
    return f->dropped || (f->kind != PASS && !f->arr && f->member == 3 && !f->keep_member);
}

static void str_start(json_keep_t *k)
{
    k->in_str = true;
    k->last_len = 0;
    k->last[0] = 0;
    k->last_long = false;
}

static void str_char(json_keep_t *k, char c)
{
    if (k->last_len + 1 < JSON_KEEP_NAME) { k->last[k->last_len++] = c; k->last[k->last_len] = 0; }
    else k->last_long = true;
}

static bool open_value(json_keep_t *k, char c)
{
    json_keep_frame_t *f = top(k);
    bool drop = dropping(k);
    int kind = PASS;
    if (f && !f->dropped && f->kind != PASS && !f->arr) kind = c == '{' ? child_kind(k, f->kind) : PASS;
    else if (c == '{' && !drop && !k->themes_seen && !k->last_long && !strcmp(k->last, "themes")) {
        kind = THEMES;
        k->themes_seen = true;
    }
    if (f && f->kind == THEME && strcmp(k->last, "modes")) kind = PASS;
    if (k->deep || k->depth == JSON_KEEP_DEPTH) {
        k->deep++;
        if (!k->deep) k->deep = 1;
    } else {
        json_keep_frame_t *n = &k->st[k->depth++];
        memset(n, 0, sizeof(*n));
        n->kind = (unsigned char)kind;
        n->arr = c == '[';
        n->dropped = drop;
    }
    return drop || put(k, &c, 1);
}

static bool close_value(json_keep_t *k, char c)
{
    bool drop;
    if (k->deep) { drop = k->st[k->depth - 1].dropped; k->deep--; }
    else if (k->depth) { drop = k->st[k->depth - 1].dropped; k->depth--; }
    else drop = false;
    return drop || put(k, &c, 1);
}

bool json_keep_feed(json_keep_t *k, const char *data, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char c = data[i];
        json_keep_frame_t *f = top(k);
        bool filtered = f && !f->dropped && f->kind != PASS && !f->arr;   /* members picked here */
        if (k->in_str) {
            bool end = false;
            if (k->esc) { k->esc = false; str_char(k, c); }
            else if (c == '\\') { k->esc = true; str_char(k, c); }
            else if (c == '"') { k->in_str = false; end = true; }
            else str_char(k, c);
            if (filtered && f->member == 1) {     /* a member's name: written once it's known */
                if (end) f->member = 2;           /* whether to keep it */
                continue;
            }
            if (dropping(k)) continue;
            if (!put(k, &c, 1)) return false;
            continue;
        }
        if (filtered) {
            switch (f->member) {
            case 0:                               /* before a key: commas and blanks dropped */
                if (c == '"') { str_start(k); f->member = 1; }
                else if (c == '}' && !close_value(k, c)) return false;
                continue;
            case 1: continue;
            case 2:                               /* after the key: its colon */
                if (c != ':') continue;
                f->keep_member = wanted(k, f->kind);
                f->member = 3;
                if (f->keep_member) {
                    if (f->any && !put(k, ",", 1)) return false;
                    if (!put(k, "\"", 1) || !put(k, k->last, k->last_len) || !put(k, "\":", 2)) return false;
                    f->any = true;
                }
                continue;
            case 3:                               /* the value; it ends at a comma or the object's end */
                if (c == ',' || c == '}') {
                    f->member = 0;
                    f->keep_member = false;
                    if (c == '}' && !close_value(k, c)) return false;
                    continue;
                }
                if (c == ' ' || c == '\n' || c == '\r' || c == '\t') continue;
                break;
            }
        }
        if (c == '"') {
            str_start(k);
            if (!dropping(k) && !put(k, &c, 1)) return false;
        } else if (c == '{' || c == '[') {
            if (!open_value(k, c)) return false;
        } else if (c == '}' || c == ']') {
            if (!close_value(k, c)) return false;
        } else if (!dropping(k) && !put(k, &c, 1)) return false;
    }
    return !k->failed;
}

char *json_keep_take(json_keep_t *k)
{
    char *o = k->failed ? NULL : k->out;
    if (k->failed) free(k->out);
    k->out = NULL;
    k->len = k->cap = 0;
    return o;
}

void json_keep_reset(json_keep_t *k)
{
    free(k->out);
    k->out = NULL;
    k->len = k->cap = 0;
    k->failed = false;
    memset(k->st, 0, sizeof(k->st));
    k->depth = k->deep = 0;
    k->in_str = k->esc = k->themes_seen = false;
    k->last[0] = 0;
    k->last_len = 0;
    k->last_long = false;
}

void json_keep_free(json_keep_t *k)
{
    free(k->out);
    k->out = NULL;
    k->len = k->cap = 0;
}
