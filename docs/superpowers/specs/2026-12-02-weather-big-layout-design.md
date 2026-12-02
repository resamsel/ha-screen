# Weather widget: big layout (issue #96, part 1)

## Why
Readability from across the room. Large weather blocks currently show a 52 px icon,
a 28 px temperature and a fixed 72 px forecast row, leaving most of the block empty.

## Goals / non-goals
- Goal: on large blocks, a layout where icon and temperature are readable at a distance;
  forecast icons 2–3x today's 26 px.
- Goal: small blocks look exactly as today.
- Non-goal: other widgets (graph, glance, values) — later parts of #96.
- Non-goal: sharper MDI bitmaps (weather icons are drawn from shapes, so they scale cleanly).
- Anti-goal: text clipped or overlapping on any screen (portrait, landscape, round AMOLED).

## Approaches
- A. Scale today's layout in place: icon, temperature font and forecast grow with the block.
  Least risk, but keeps the condition/name text competing with the big parts.
- **B. Big layout (picked by the user):** on large blocks, switch to a separate arrangement
  built around one huge icon and a huge temperature.

## Design (B)
- **When:** the current-weather area (after reserving the forecast row) is at least
  ~110 px tall and 200 px wide. Otherwise today's code path runs unchanged. *(Claude's call;
  thresholds tuned on device.)*
- **Current weather:** icon and temperature side by side, centred as a pair. The icon is
  sized to the area height (no 52 px cap, up to ~140 px). The temperature uses the largest
  `lv_font_clock_*` (digits, `.`, `-` only) that fits, with the unit in latin_22/28 next to it.
  Below them, the condition in latin_22 and humidity in montserrat_14 on one line.
  The name is shown small (latin_14) at the top only if there is room, else dropped.
  *(Claude's calls.)*
- **Forecast:** row height scales with the block (72 px → up to ~130 px). Icon 26 → up to
  ~64 px; high temperature latin_16 → latin_22/28, low and day label one step larger.
  Columns stay "as many as fit", with the minimum column width scaling with the icon.
- **Theme redraws, updates, screensaver:** unchanged behaviour; `wx_place` gets a branch
  for the big layout. The moon bitmap cache keeps 4 sizes (enough: current + forecast).
- **Memory:** shapes are LVGL objects; only the moon image grows (~20 KB at 140 px). OK
  on the no-PSRAM board.

## Left to the builder
Exact thresholds and spacing, checked with screenshots on ThingPulse (landscape/portrait)
and the AMOLED round screen.
