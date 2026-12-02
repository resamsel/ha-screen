# Touch feedback Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Show a translucent ripple on a tap and a fading line on a swipe (#91), switchable from the config page.

**Architecture:** A pure C module `touchfx` turns per-poll touch samples into draw events (host-tested). `main.c` runs a 30 ms LVGL timer that feeds it `lv_indev_get_point`/`lv_indev_get_state` and draws the events on a click-transparent container on `lv_layer_top()`: ripples by `lv_anim`, trail segments from a pool of 16 reused `lv_line` objects.

**Tech Stack:** ESP-IDF 5.3, LVGL 8.4, C11, host tests via `test/run.sh`.

**Spec:** `docs/superpowers/specs/2026-12-02-touch-feedback-design.md`

## Global Constraints

- No allocation per touch: fixed pool of 16 trail segments, fixed pool of 4 ripples.
- Overlay is never clickable/scrollable and sits below the saver, wake and notification layers.
- Ripple ~350 ms, trail segment fade ~400 ms, theme accent colour at ~40% opacity.
- Setting "Show touches": NVS namespace `ui`, key `touch`, default on, toggle on the Display config page next to "Show FPS".
- Tap = press+release with travel ≤ `TFX_TRAVEL_PX` (12).

## Review Focus

- Release without any prior sample (press and release inside one poll): still a tap, no crash.
- Finger held still for seconds: no repeated events.
- Swipe faster than the pool refills (more than 16 segments within 400 ms): oldest segment is reused, no crash, no leak.
- Toggle off while a ripple/trail is mid-animation: overlay hides, nothing stays on screen.
- Touch on the saver/wake layer (screen off): no marks drawn above it.

---

### Task 1: `touchfx` state machine

**Files:**
- Create: `main/touchfx.h`, `main/touchfx.c`, `test/touchfx_test.c`
- Modify: `test/run.sh` (add compile+run line like the others)

**Interfaces:**
- Produces:
  ```c
  #define TFX_TRAVEL_PX 12
  #define TFX_SEG_MIN_PX 4
  typedef enum { TFX_NONE, TFX_TAP, TFX_SEG } tfx_kind_t;
  typedef struct { tfx_kind_t kind; int x0, y0, x1, y1; } tfx_ev_t;   /* TAP uses x0,y0 */
  typedef struct { bool down, swiping; int sx, sy, lx, ly; } tfx_t;   /* zero-init = idle */
  tfx_ev_t tfx_step(tfx_t *t, bool down, int x, int y);
  ```

- [ ] **Step 1: Write failing tests** in `test/touchfx_test.c` (assert-based, like `test/curve_test.c`): `test_tap_emits_on_release` (down at 50,60 → NONE; up → TAP x0=50,y0=60); `test_small_jitter_is_tap` (moves 8 px then up → TAP at last point); `test_swipe_emits_segments` (down 0,0; move to 20,0 → SEG (0,0)-(20,0); move to 22,0 → NONE (<4 px); move to 30,0 → SEG (20,0)-(30,0); up → NONE); `test_held_still_is_silent` (200 steps down at same point → all NONE); `test_up_while_idle_is_silent`; `test_press_release_single_sample` (down then up with no moves → TAP).
- [ ] **Step 2:** Add to `test/run.sh`: `gcc -std=c11 -Wall -Werror -I main main/touchfx.c test/touchfx_test.c -o /tmp/touchfx_test` and `/tmp/touchfx_test`. Run the same gcc line locally; expected: fails (no `touchfx.c`).
- [ ] **Step 3:** Implement `tfx_step` per the interface. Distance uses squared integer compare. The segment origin is the previous emitted point (`lx,ly`), not the previous sample.
- [ ] **Step 4:** Run the gcc line and the binary; expected: all pass.
- [ ] **Step 5:** `git add main/touchfx.* test/touchfx_test.c test/run.sh && git commit -m "feat: touch feedback state machine (#91)"` (end the message with the Co-Authored-By line).

### Task 2: Overlay, drawing and setting in `main.c`

**Files:**
- Modify: `main/main.c` (state vars near `s_show_fps` line ~236; load near line 373; save in `orient_save` near line 5349; toggle in the Display page next to `cfg_toggle("Show FPS", …)` line ~4441; init in `screen_init` line ~3926), `main/CMakeLists.txt` (add `touchfx.c` to SRCS), `README.md` (one line under the config page description).

**Interfaces:**
- Consumes: `tfx_t`, `tfx_step`, `tfx_ev_t` from Task 1; `lvgl_touch_indev`; the theme accent colour accessor already used for buttons (find with `grep -n accent main/main.c`).
- Produces (static in main.c): `static bool s_show_touch` (default true); `static void touchfx_init(void)`; `static void touchfx_poll(lv_timer_t *t)`; `static void touch_cb(lv_event_t *e)` mirroring `fps_cb` (ignore when `s_swiped`, flip, `orient_save()`, hide overlay when off).

- [ ] **Step 1:** Add `touchfx.c` to `main/CMakeLists.txt`; add `s_show_touch` with NVS load/save exactly like `s_show_fps` (key `"touch"`; default true when the key is missing).
- [ ] **Step 2:** `touchfx_init()`, called from `screen_init()` *before* `saver_create()` so the overlay is created first and lies beneath the saver/wake/notify layers: create the container (`lv_obj_remove_style_all`, size 100%, flags cleared: CLICKABLE, SCROLLABLE, and add `LV_OBJ_FLAG_EVENT_BUBBLE`-free; `lv_obj_add_flag(OVERLAY_NOT_CLICKABLE)` — i.e. never clickable), create 16 pooled `lv_line` + 4 pooled `lv_obj` circles, all hidden, and a 30 ms `lv_timer` running `touchfx_poll`.
- [ ] **Step 3:** `touchfx_poll`: return early (and hide the container) when `!s_show_touch` or the screen is saved/off (reuse the existing predicate the wake layer uses; `grep -n "s_wake_layer\|screen_wake" main/main.c`). Otherwise read `lv_indev_get_state(lvgl_touch_indev)`/`lv_indev_get_point`, call `tfx_step`, and draw: TAP → take the next ripple from the pool, place at (x0,y0), run an `lv_anim` growing size 8→56 px while opacity goes 40%→0 over 350 ms, hide on completion; SEG → take the next pool line (round-robin, reusing the oldest), set its two points (the point array must be static per pool slot), width 10, opacity 40%, run an `lv_anim` fading opacity to 0 over 400 ms, hide on completion. Cancel the slot's running anim (`lv_anim_del`) before reuse.
- [ ] **Step 4:** Add `cfg_toggle("Show touches", s_show_touch, touch_cb)` under "Show FPS"; add the README line.
- [ ] **Step 5:** Build all three boards (see `docs/development.md` for the exact commands) and confirm no warnings.
- [ ] **Step 6:** Flash a board and verify with the screenshot tool/`mcp` device flow in `docs/development.md`: tap shows a ripple; a swipe shows a fading trail; both vanish in under half a second; page swipes and taps still work; toggle off removes them; setting survives a reboot; the marks line up with the finger in portrait **and** landscape (rotated coordinates), and nothing is drawn over the saver.
- [ ] **Step 7:** Commit: `feat: tap ripple and swipe trail with a Show touches setting (#91)` (with Co-Authored-By line).
