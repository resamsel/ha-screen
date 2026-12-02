# Weather Big Layout Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Large weather blocks switch to a layout with a huge icon and temperature and a taller forecast row, readable from across the room.

**Architecture:** All sizing decisions go into a new pure-C module `main/wx_layout.c` (no LVGL, host-tested like `grid.c`). `main.c`'s `create_weather` / `wx_place` / `wx_draw_forecast` ask it for a geometry struct and take the big branch when `big` is set; the small path stays byte-for-byte as today.

**Tech Stack:** C11, ESP-IDF 5.3, LVGL 8, host tests via `test/run.sh` (gcc in the IDF docker image).

**Spec:** `docs/superpowers/specs/2026-12-02-weather-big-layout-design.md`

## Global Constraints

- Small blocks: today's layout unchanged.
- Big layout when the current-weather area (after reserving the forecast row) is ≥ 110 px tall and ≥ 200 px wide.
- Current icon: sized to area height, max 140 px. Forecast icon: 26 → max 64 px. Forecast row: 72 → max 130 px.
- Temperature in the largest `lv_font_clock_*` (24…72, digits/`.`/`-`/space only) that fits; unit stays a latin font (latin_22 or latin_28).
- Condition latin_22 + humidity montserrat_14 on one line below; name latin_14 at the top only if it fits, else hidden.
- No text clipped or overlapping: ThingPulse landscape 480x320 / portrait 320x480, AMOLED round screen.
- Moon cache stays 4 entries.

## Review Focus

- Temperatures like `-12.5` or `103` must fit beside the icon: the font pick uses the widest realistic string (`-88.8`), not the current text.
- A block just over the threshold (110x200) must not overlap: icon + gap + temp width ≤ area width, shrink icon first.
- Forecast with many columns on a narrow block: column min width scales with icon (`icon + 12`), so fewer columns, never squashed icons.
- Theme switch / reconnect redraws the big layout with the same sizes (sizes come from `wx_layout`, not from live object sizes that might be stale).
- No-forecast card on a big block: whole height goes to the current weather, icon capped at 140.

---

### Task 1: `wx_layout` sizing module

**Files:**
- Create: `main/wx_layout.h`, `main/wx_layout.c`
- Create: `test/wx_layout_test.c`
- Modify: `test/run.sh` (add build + run line, same style as `grid_test`)
- Modify: `main/CMakeLists.txt` (add `"wx_layout.c"` to SRCS)

**Interfaces:**
- Produces:
```c
#define WX_CLOCK_N 10   /* lv_font_clock_24,28,32,36,40,44,48,56,64,72 */
typedef struct {
    int big;            /* 0: use today's layout, rest unset */
    int cur_h;          /* current-weather area height (block h minus forecast row etc.) */
    int fc_h;           /* forecast row height, 0 when no forecast */
    int icon;           /* current icon size (even) */
    int temp_font;      /* index 0..WX_CLOCK_N-1 into the clock fonts */
    int fc_icon;        /* forecast icon size (even) */
    int fc_colw;        /* minimum forecast column width = fc_icon + 12 */
    int fc_big_text;    /* 1: forecast hi latin_22 / lo+day latin_16; 0: today's 16/12 */
    int show_name;      /* 1 when name line fits on top */
} wx_geom_t;

/* w,h: the inner block size create_weather uses today (after CARD_INSET and side margins);
 * forecast: card has show_forecast. digit_w[k]: width in px of "-88.8" in clock font k,
 * passed in by main.c (lv_txt_get_size) so the module stays LVGL-free. */
wx_geom_t wx_layout(int w, int h, int forecast, const int digit_w[WX_CLOCK_N]);
```

- [ ] **Step 1: Write failing tests** in `test/wx_layout_test.c` (use a fake `digit_w` table `{60,70,80,90,100,110,120,140,160,180}`):
  - `small_stays_small`: `wx_layout(300,100,0,dw).big == 0`; `wx_layout(190,300,0,dw).big == 0`.
  - `threshold`: `wx_layout(200,110,0,dw).big == 1`.
  - `no_forecast_icon_cap`: `wx_layout(480,320,0,dw)` → `fc_h==0`, `icon==140`, `temp_font==9`.
  - `forecast_row_scales`: `wx_layout(480,320,1,dw)` → `72 < fc_h && fc_h <= 130`, `26 < fc_icon && fc_icon <= 64`, `fc_colw == fc_icon+12`, `cur_h >= 110`, `big==1`.
  - `fits_width`: for every w in 200..480 step 10 and h in 110..480 step 10, if big: `icon + 12 + dw[temp_font] + 40 /*unit*/ <= w` and `icon % 2 == 0`.
  - `forecast_too_small_falls_back`: `wx_layout(300,170,1,dw)` → if `cur_h < 110` then `big==0`.
- [ ] **Step 2: Run** `docker run --rm -v "$PWD":/project -w /project espressif/idf:v5.3.2 sh test/run.sh` → FAIL (wx_layout.h missing).
- [ ] **Step 3: Implement `wx_layout`.** Order: forecast row `fc_h = clamp(h*30/100, 72, 130)` when forecast, `cur_h = h - fc_h - 16` (FC_TOP+FC_BOTTOM); big iff `cur_h>=110 && w>=200`. `icon = min(140, cur_h - 40 /*condition line*/ - (show_name?18:0))`, rounded down to even; pick largest `temp_font` with `icon + 12 + dw[k] + 40 <= w`, if none at k=0 shrink icon until it fits (min 64, else `big=0`). `show_name = cur_h - icon - 40 >= 18`. `fc_icon = clamp(fc_h - 66, 26, 64)` even; `fc_big_text = fc_h >= 100`.
- [ ] **Step 4: Run** host tests → PASS.
- [ ] **Step 5: Commit** `feat: weather big-layout sizing (#96)`.

### Task 2: Big layout in the weather card

**Files:**
- Modify: `main/main.c` — `create_weather` (~1365), `wx_place` (~1440), `wx_draw_forecast` (~1501), weather constants block (~1213).

**Interfaces:**
- Consumes: `wx_layout()`, `wx_geom_t` from Task 1.
- Produces: `static wx_geom_t s_wx_geom[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS];` (sizes reused by redraws; Review Focus 4).

- [ ] **Step 1:** In `create_weather`, after computing `w`,`h` (before the forecast reservation), build `digit_w[]` once (static, `lv_txt_get_size` of `"-88.8"` in each clock font) and call `wx_layout`; store in `s_wx_geom`. If `!big`, run the existing code unchanged.
- [ ] **Step 2:** Big branch: forecast box height `fc_h`; current area `cur_h`. Icon box `icon`x`icon`; temperature label in `clock_fonts[temp_font]`, unit label latin_28 if `temp_font>=6` else latin_22; icon+temp centred as a pair vertically in `cur_h - 40 - name`; condition (latin_22, LONG_DOT) and humidity (montserrat_14) on one line below; name latin_14 at top, hidden when `!show_name`. Mark the bg user_data with a distinct value (e.g. `-2`) so `wx_place` knows.
- [ ] **Step 3:** `wx_place` big branch: recentre icon+temp pair horizontally using actual label widths; condition width = area width − humidity width − 8.
- [ ] **Step 4:** `wx_draw_forecast`: when `s_wx_geom[pg][i].big`, use `fc_colw` for column count, `fc_icon` for the icon, and when `fc_big_text` latin_22 hi / latin_16 lo and day; y positions derived from `fc_h` (day at 0, icon below, hi, lo stacked to the bottom). Otherwise unchanged.
- [ ] **Step 5: Build both boards:** `idf.py build`, `tools/idf-thingpulse.sh build`, `tools/idf-amoled.sh build` → all succeed, no warnings in `main.c`.
- [ ] **Step 6: Verify on device:** flash, put a weather card in a full-screen and a half-height block, with and without forecast, in landscape and portrait; take screenshots with `tools/screenshot.py`. Expected: big layout on large blocks, no clipping/overlap; small blocks identical to before. Switch theme once and check the redraw.
- [ ] **Step 7: Commit** `feat: big weather layout on large blocks (#96)`.
