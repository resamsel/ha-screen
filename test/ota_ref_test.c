/* Host tests for main/ota_ref.c. Build/run: see test/run.sh */
#include <assert.h>
#include <string.h>
#include "ota_ref.h"

int main(void)
{
    char o[256];
    assert(ota_ref_url("v1.4.0", "ha-screen.bin", o, sizeof o) &&
           !strcmp(o, "https://github.com/resamsel/ha-screen/releases/download/v1.4.0/ha-screen.bin"));
    assert(ota_ref_url("latest", "ha-screen-amoled.bin", o, sizeof o) &&
           !strcmp(o, "https://github.com/resamsel/ha-screen/releases/latest/download/ha-screen-amoled.bin"));
    assert(ota_ref_url("https://github.com/resamsel/ha-screen/releases/download/test/ha-screen.bin", "x", o, sizeof o) &&
           !strcmp(o, "https://github.com/resamsel/ha-screen/releases/download/test/ha-screen.bin"));
    assert(!ota_ref_url("http://github.com/a/b.bin", "x", o, sizeof o));
    assert(!ota_ref_url("https://evil.example/a.bin", "x", o, sizeof o));
    assert(!ota_ref_url("https://github.com.evil.example/a.bin", "x", o, sizeof o));
    assert(!ota_ref_url("https://github.com@evil.example/a.bin", "x", o, sizeof o));
    assert(!ota_ref_url("https://github.com", "x", o, sizeof o));
    assert(!ota_ref_url("https://github.com/a b.bin", "x", o, sizeof o));
    assert(!ota_ref_url("", "x", o, sizeof o));
    assert(!ota_ref_url("v1/../x", "x", o, sizeof o));
    assert(!ota_ref_url("..", "x", o, sizeof o));
    char s[20];
    assert(!ota_ref_url("v1.4.0", "ha-screen.bin", s, sizeof s) && !s[0]);
    return 0;
}
