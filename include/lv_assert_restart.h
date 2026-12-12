/* LVGL's assert handler (CONFIG_LV_ASSERT_HANDLER_INCLUDE): LVGL halts in an endless loop by
 * default, which on an out-of-memory freezes the screen until the watchdog complains forever.
 * Abort instead: the panic handler restarts the board. */
#pragma once
#include <stdlib.h>
#undef LV_ASSERT_HANDLER
#define LV_ASSERT_HANDLER abort();
