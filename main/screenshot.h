/* Screenshots over the USB cable (see screenshot.c, tools/screenshot.py) */
#pragma once
void screenshot_start(void);   /* after LVGL is up */
/* "S" instead of "s": calls this first (LVGL lock held), e.g. to show what a touch shows */
void screenshot_set_touch_cb(void (*cb)(void));
/* "0".."9": switch to that page (LVGL lock held) */
void screenshot_set_page_cb(void (*cb)(int page));
/* "T<x>,<y>\n": a tap at that screen point (LVGL lock held), for testing */
void screenshot_set_tap_cb(void (*cb)(int x, int y));
/* 'V<n>' over USB: show dashboard view n (for testing) */
void screenshot_set_view_cb(void (*cb)(int));
/* R<n>: turn the screen to rotation n (0..3), as the IMU would */
void screenshot_set_rot_cb(void (*cb)(int));
/* M<n>: set the theme, 0 dark, 1 light (for testing; written to HA's theme helper like a tap) */
void screenshot_set_theme_cb(void (*cb)(int));
/* 'C<n>' over USB: open config panel page n, 'C9' closes it (for screenshots) */
void screenshot_set_cfg_cb(void (*cb)(int));
