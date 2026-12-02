# Touch feedback (#91)

## Intent
Show a brief, translucent mark under the finger so the user sees that a touch registered. A tap gets a ripple; a swipe gets a wide line that fades out. It must never interfere with input.

## Goals / non-goals
- Goals: tap ripple, swipe trail, all three boards, no per-touch allocation, user-switchable.
- Non-goals: per-widget feedback, haptics, drawing on the saver/wake layers.
- Anti-goal: anything that swallows or delays touches, or costs visible FPS.

## Approaches
1. **Overlay on `lv_layer_top()` driven by an indev-polling timer (chosen).** No per-widget hooks; one place.
2. Custom LVGL draw hook: invasive, touches the flush path. Rejected.

## Design (author's calls)
- One click-transparent container on `lv_layer_top()`, below the saver, wake and notification layers.
- A ~30 ms LVGL timer reads `lv_indev_get_point` / `lv_indev_get_state` on `lvgl_touch_indev`.
- Tap (press+release without travel): circle grows and fades over ~350 ms (`lv_anim` on size and opacity), theme accent at ~40% opacity.
- Swipe: while pressed, sample points; draw short line segments from a pool of 16 `lv_line` objects, each fading out within ~400 ms. Pool objects are reused; nothing is allocated per touch.
- Config page toggle "Show touches" (like Show FPS), default on, stored in NVS.

## Left to the builder
Exact sizes, colours, tap-vs-swipe travel threshold, ripple pool size.
