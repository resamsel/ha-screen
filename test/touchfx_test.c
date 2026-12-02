#include <assert.h>
#include <stdio.h>
#include "touchfx.h"

static void test_tap_emits_on_release(void)
{
    tfx_t t = {0};
    assert(tfx_step(&t, true, 50, 60).kind == TFX_NONE);
    tfx_ev_t e = tfx_step(&t, false, 0, 0);
    assert(e.kind == TFX_TAP && e.x0 == 50 && e.y0 == 60);
    assert(tfx_step(&t, false, 0, 0).kind == TFX_NONE);
}

static void test_small_jitter_is_tap(void)
{
    tfx_t t = {0};
    tfx_step(&t, true, 50, 60);
    assert(tfx_step(&t, true, 58, 60).kind == TFX_NONE);
    tfx_ev_t e = tfx_step(&t, false, 0, 0);
    assert(e.kind == TFX_TAP && e.x0 == 58 && e.y0 == 60);
}

static void test_swipe_emits_segments(void)
{
    tfx_t t = {0};
    tfx_step(&t, true, 0, 0);
    tfx_ev_t e = tfx_step(&t, true, 20, 0);
    assert(e.kind == TFX_SEG && e.x0 == 0 && e.y0 == 0 && e.x1 == 20 && e.y1 == 0);
    assert(tfx_step(&t, true, 22, 0).kind == TFX_NONE);
    e = tfx_step(&t, true, 30, 0);
    assert(e.kind == TFX_SEG && e.x0 == 20 && e.x1 == 30);
    assert(tfx_step(&t, false, 0, 0).kind == TFX_NONE);
}

static void test_held_still_is_silent(void)
{
    tfx_t t = {0};
    for (int i = 0; i < 200; i++) assert(tfx_step(&t, true, 10, 10).kind == TFX_NONE);
}

static void test_up_while_idle_is_silent(void)
{
    tfx_t t = {0};
    assert(tfx_step(&t, false, 5, 5).kind == TFX_NONE);
}

static void test_press_release_single_sample(void)
{
    tfx_t t = {0};
    tfx_step(&t, true, 7, 9);
    tfx_ev_t e = tfx_step(&t, false, 0, 0);
    assert(e.kind == TFX_TAP && e.x0 == 7 && e.y0 == 9);
}

int main(void)
{
    test_tap_emits_on_release();
    test_small_jitter_is_tap();
    test_swipe_emits_segments();
    test_held_still_is_silent();
    test_up_while_idle_is_silent();
    test_press_release_single_sample();
    puts("touchfx_test: ok");
    return 0;
}
