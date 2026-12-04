#include "ota_ref.h"
#include <stdio.h>
#include <string.h>

#define REPO "resamsel/ha-screen"

static bool tag_ok(const char *s)
{
    size_t n = strlen(s);
    if (n == 0 || n > 64 || s[0] == '.') return false;
    for (; *s; s++)
        if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z') || *s == '.' || *s == '-' || *s == '_' || *s == '+')) return false;
    return true;
}

static bool host_ok(const char *url)
{
    static const char *const HOSTS[] = { "github.com", "objects.githubusercontent.com", "release-assets.githubusercontent.com" };
    const char *h = url + 8;
    size_t n = strcspn(h, "/");
    for (size_t i = 0; i < sizeof HOSTS / sizeof HOSTS[0]; i++)
        if (n == strlen(HOSTS[i]) && !strncmp(h, HOSTS[i], n)) return true;
    return false;
}

bool ota_ref_url(const char *ref, const char *asset, char *out, size_t n)
{
    int w;
    if (n) out[0] = 0;
    if (!ref || !asset || !n) return false;
    if (!strncmp(ref, "https://", 8)) {
        if (!host_ok(ref) || strlen(ref) >= n) return false;
        for (const char *p = ref; *p; p++)
            if ((unsigned char)*p <= ' ' || *p == '"' || *p == '\\' || *p == '\x7f') return false;
        if (!strchr(ref + 8, '/') || ref[strlen(ref) - 1] == '/') return false;   /* a file, not a host */
        memcpy(out, ref, strlen(ref) + 1);
        return true;
    }
    if (!tag_ok(ref)) return false;
    if (!strcmp(ref, "latest")) w = snprintf(out, n, "https://github.com/" REPO "/releases/latest/download/%s", asset);
    else w = snprintf(out, n, "https://github.com/" REPO "/releases/download/%s/%s", ref, asset);
    if (w < 0 || (size_t)w >= n) { out[0] = 0; return false; }
    return true;
}
