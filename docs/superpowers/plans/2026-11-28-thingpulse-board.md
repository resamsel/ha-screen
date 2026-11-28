# ThingPulse ePulse Feather 3.5" Board Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** ha-screen builds, runs, releases and updates over the air on the ThingPulse ePulse Feather (ESP32 + 3.5" ILI9488/FT6236 FeatherWing), where a page shows a dashboard section with HA's own card grid; the Waveshare ESP32-C6 build stays as it is.

**Architecture:** The board is a build-time choice (Kconfig `HA_SCREEN_BOARD`, per-target `sdkconfig.defaults.<target>`, one `esp_bsp` driver set per board). HA grid placement is pure C: `layout.c` gains a card level (`layout_card_t`) compiled only for the ThingPulse (`LAYOUT_GRID`), `main/grid.c` flows cards over 12 columns and cuts off at the screen bottom, `main/grid_page.c` turns a page into per-item blocks; `main.c` draws every renderer into those blocks instead of its portrait/landscape slots.

**Tech Stack:** ESP-IDF 5.3.2 (esp32 and esp32c6), LVGL 8.4, esp_lvgl_port, `atanisoft/esp_lcd_ili9488`, `espressif/esp_lcd_touch_ft5x06`, cJSON, host gcc tests via `test/run.sh`, GitHub Actions.

**Spec:** `docs/superpowers/specs/2026-11-28-thingpulse-board-design.md`

## Global Constraints

- Kconfig choice `HA_SCREEN_BOARD` = `WAVESHARE_C6_147` (default) or `THINGPULSE_EPULSE_35`; symbols `CONFIG_HA_SCREEN_BOARD_WAVESHARE_C6_147`, `CONFIG_HA_SCREEN_BOARD_THINGPULSE_EPULSE_35`; `sdkconfig.defaults.esp32c6` and `sdkconfig.defaults.esp32` so `idf.py set-target esp32` yields a working ThingPulse config.
- ThingPulse hardware: ESP32-D0WD-V3, 8 MB flash, 4 MB QSPI PSRAM, CH343 USB-serial (console on UART0). Display ILI9488 320x480, SPI SCLK 5, MOSI 18, MISO 19, CS 15, DC 2, RST 4, 27 MHz first (then try 40 MHz); 18-bit pixels (driver converts RGB565); backlight GPIO 32 PWM. Touch FT6236 (ft5x06 driver) I2C 0x38, SDA 23, SCL 22, no INT/RST, polled. No IMU. BOOT button GPIO 0 (to verify).
- Grid: 12 columns across the screen width, row height 56 px, gap 8 px; ~7 rows in portrait 320x480, ~4-5 in landscape 480x320. A section with `column_span` > 1 still maps its full width onto the 12 screen columns.
- Placement: cards in order, left to right, wrapping when the columns don't fit (HA's CSS-grid flow); `rows: auto` cards get the height their configuration needs, in whole rows, not live data.
- Cut-off: once a card's bottom would pass the screen bottom, that card and everything after it in the section are dropped; no scrolling, no continuation page.
- Heading card in first position = page title (status line), no grid row; any later heading = full-width row, one grid row tall, small label (title font, left-aligned). One grid block per HA card; multi-item cards (history-/statistics-graph, entities, glance) stack their items inside their block.
- Unsupported cards (`custom:*`, `logbook`, ...) keep their spot empty. Hidden cards take no space. The board subscribes to all cards of a section (up to the per-page limit); cut-off only decides what is drawn.
- Per-page limit `LAYOUT_MAX_ROWS`: 4 on the Waveshare (unchanged), 16 on the ThingPulse.
- Text starts at today's sizes and grows to at most 2-3x only when the card's block has room (half-width tile keeps today's size); icons scale with their text; only fonts built into the firmware (new sizes via `tools/make_fonts.py`).
- Waveshare: no change to look or behaviour (rows stacked in portrait, columns in landscape, ignores HA's grid); `partitions.csv` unchanged; asset names `ha-screen.bin` / `ha-screen-full.bin` unchanged.
- ThingPulse release assets: `ha-screen-thingpulse.bin` / `ha-screen-thingpulse-full.bin` (merged with `--chip esp32`); `HA_OTA_URL` per board; `mdi_icons.bin` shared; OTA never changes the partition table; image chip-ID check stays on.
- ThingPulse has its own partition table (`partitions.thingpulse.csv`) with a bigger `cache`; CI builds both targets.
- Commit messages end with the line `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

### Board commands (decided once, used in every task)

| | Waveshare (unchanged) | ThingPulse |
|---|---|---|
| Build | `idf.py build` | `tools/idf-thingpulse.sh build` |
| Configure only | `idf.py reconfigure` | `tools/idf-thingpulse.sh reconfigure` |
| Flash | `idf.py -p $(ls /dev/cu.usbmodem* \| head -1) flash` | `tools/idf-thingpulse.sh -p /dev/cu.usbserial-59170087601 flash` |
| Serial log (20 s) | `stty -f $(ls /dev/cu.usbmodem* \| head -1) 115200; timeout 20 cat $(ls /dev/cu.usbmodem* \| head -1)` | `stty -f /dev/cu.usbserial-59170087601 115200; timeout 20 cat /dev/cu.usbserial-59170087601` |
| Build dir / sdkconfig | `build/`, `sdkconfig` (committed) | `build-thingpulse/`, `sdkconfig.thingpulse` (git-ignored) |

Host tests (every task that touches C under `main/`): `docker run --rm -v "$PWD":/project -w /project espressif/idf:v5.3.2 sh test/run.sh`.
esptool for anything outside `idf.py`: `~/Library/Python/3.9/bin/esptool.py` (not on PATH).

**Waveshare check "W"** (run after every firmware task): `idf.py build` succeeds; `git diff --stat sdkconfig` shows only added `CONFIG_HA_SCREEN_*` lines; `build/lvgl_example.bin` stays under the 0x2B0000-byte slot; host tests pass (they build `layout.c` without `LAYOUT_GRID` and pin `sizeof(ha_layout_t) == 14036`). Tasks 10-14 additionally flash a Waveshare board and compare `tools/screenshot.py` output of page 0 in both orientations with the pre-change screenshot (same rows, fonts and positions).

## Review Focus

- A real dashboard's odd grid sizes: `grid_options.columns: "full"`, `0`, `13`, `-3`, `3.5`, `rows: "auto"` on a tile, old `layout_options.grid_columns: 4`/`"full"` -> clamped to a sane 1..12 / default, never a zero-width card or a hang. -> Task 2 `grid_options_garbage`, `layout_options_converted`.
- First (or only) card taller than the screen (calendar/thermostat default 6-7 rows in landscape 480x320 = 5 rows): the page must not go blank; the card is clamped to the screen height. -> Task 1 `tall_first_card_clamped`.
- A card hidden by a condition flows the cards below it up and brings cut-off cards back; rotating portrait<->landscape re-cuts the same page, and callbacks/taps for cards that are cut off in the current orientation find no widget. -> Task 4 `visible_flows_up`, Task 5 `page_blocks_orientation_recut`, Task 10 NULL-safety step.
- Entities/glance cards with more entities than the 16-item page limit, or more than 16 cards, truncate cleanly: card ranges stay consistent with `items[]`, later cards are skipped. -> Task 3 `item_cap_keeps_ranges`.
- A section whose cards are all unsupported or filtered out (only empty spots) must not become a blank page, and a view with no usable page must keep the layout currently shown. -> Task 4 `only_empty_spots_page_dropped`.

## File Structure

| Path | Action | Responsibility |
|---|---|---|
| `main/grid.h`, `main/grid.c` | create | Pure grid geometry: constants, `grid_max_rows`, `grid_place` (flow, wrap, clamp, cut-off) |
| `main/grid_page.h`, `main/grid_page.c` | create | `LAYOUT_GRID` only: page -> per-item blocks (`grid_page_blocks`), `grid_text_step`, `grid_text_is_numeric` |
| `main/layout.h`, `main/layout.c` | modify | `LAYOUT_GRID` switch, `LAYOUT_MAX_ROWS` 16, `layout_card_t`, `LAYOUT_HEADING`, grid sizes/defaults/`column_span`/headings/empty spots at parse; card-aware filter, visible, sanitize |
| `main/layout_store.c`, `main/cache_store.c/.h` | modify | cache slot sizes per board, static size assert |
| `main/main.c` | modify | board constants from `bsp_board.h`, grid blocks in `graph_block`, cut-off handling, headings, text growth, per-renderer block fitting, no-IMU, per-board rotation gap |
| `main/ha_client.c` | modify | task stack and big static arrays in PSRAM on ESP32, no page-by-value copies |
| `main/screenshot.c` | modify | USB-serial-JTAG only on the C6 (stub on ESP32) |
| `main/ota.c`, `main/ota.h`, `main/config.h` | modify | `ota_image_chip_ok` pre-check, per-board `HA_OTA_URL` |
| `main/Kconfig.projbuild` | create | `HA_SCREEN_BOARD` choice |
| `main/CMakeLists.txt`, `main/idf_component.yml` | modify | new sources, ThingPulse-only component rules |
| `components/esp_bsp/` | restructure | `waveshare_c6_147/` (moved files) and `thingpulse_epulse_35/` (new); `bsp_board.h` per board: resolution, draw lines, button GPIO, `BSP_HAS_IMU`, `BSP_BIG_BSS` |
| `sdkconfig.defaults` (+`.esp32c6`, `.esp32`) | modify/create | common / C6 / ESP32 (PSRAM, UART console, 8 MB, board choice, partition table) |
| `partitions.thingpulse.csv` | create | ThingPulse table: bigger `cache` |
| `tools/idf-thingpulse.sh`, `tools/package_release.sh` | create | per-board build wrapper; release asset naming/merging |
| `tools/make_bg.py` | modify only if the zoomed background bands (Task 14) | |
| `test/grid_test.c`, `test/grid_page_test.c`, `test/layout_grid_test.c`, `test/ota_test.c`, `test/fixtures/thingpulse_dashboard.json`, `test/run.sh` | create/modify | host tests |
| `.github/workflows/ci.yml`, `release.yml` | modify | both boards |
| `docs/development.md`, `README.md`, `.gitignore`, `dependencies.lock.esp32` | modify/create | per-board build, first USB flash, grid behaviour |

Branch: `git switch -c feat/thingpulse-board main` before Task 1.

---

### Task 1: Grid geometry and placement (pure)

**Files:**
- Create: `main/grid.h`, `main/grid.c`, `test/grid_test.c`
- Modify: `test/run.sh`, `main/CMakeLists.txt` (add `grid.c`)

**Interfaces:**
- Produces:
```c
#define GRID_COLS 12
#define GRID_ROW_H 56
#define GRID_GAP 8
#define GRID_MAX_ROWS 12                 /* occupancy map height, >= grid_max_rows of any supported screen */
typedef struct { uint8_t cols, rows; } grid_size_t;          /* a card's size in grid units */
typedef struct { int16_t x1, y1, x2, y2; } grid_rect_t;      /* inclusive pixel rectangle, 0,0 = top left of the grid */
int grid_max_rows(int screen_h);          /* (h + GAP) / (ROW_H + GAP): whole rows that fit */
/* Places cards[0..n) in order; returns how many are kept (a prefix). out[i] valid for i < kept. */
int grid_place(const grid_size_t *cards, int n, int screen_w, int screen_h, grid_rect_t *out);
```

- [ ] **Step 1: Write failing tests** in `test/grid_test.c` (plain `assert`, like `test/imu_test.c`). Screen 320x480 unless noted; tile = `{6,1}`:
```c
static void max_rows(void){ assert(grid_max_rows(480)==7 && grid_max_rows(320)==5 && grid_max_rows(56)==1 && grid_max_rows(40)==0); }
static void geometry(void){          /* {6,1}x3 */
    grid_rect_t r[3]; grid_size_t c[3]={{6,1},{6,1},{6,1}};
    assert(grid_place(c,3,320,480,r)==3);
    assert(r[0].x1==0 && r[0].x2==155 && r[0].y1==0 && r[0].y2==55);
    assert(r[1].x1==164 && r[1].x2==319 && r[1].y1==0);          /* 8 px gap, right edge = screen edge */
    assert(r[2].x1==0 && r[2].y1==64 && r[2].y2==119);           /* wrapped */
}
static void full_width(void){ grid_size_t c[1]={{12,1}}; grid_rect_t r[1]; grid_place(c,1,480,320,r); assert(r[0].x1==0 && r[0].x2==479); }
static void tall_fills_beside(void){ /* {6,2},{6,1},{6,1}: the two tiles stack next to the tall card */
    grid_size_t c[3]={{6,2},{6,1},{6,1}}; grid_rect_t r[3]; assert(grid_place(c,3,320,480,r)==3);
    assert(r[0].y2==119 && r[1].x1==164 && r[1].y1==0 && r[2].x1==164 && r[2].y1==64);
}
static void cursor_never_goes_back(void){  /* {6,1},{12,1},{6,1}: third starts row 2, not in row 0's free half */
    grid_size_t c[3]={{6,1},{12,1},{6,1}}; grid_rect_t r[3]; grid_place(c,3,320,480,r);
    assert(r[1].y1==64 && r[2].x1==0 && r[2].y1==128);
}
static void cutoff(void){ grid_size_t c[8]; grid_rect_t r[8];
    for(int i=0;i<8;i++) c[i]=(grid_size_t){12,1};
    assert(grid_place(c,8,320,480,r)==7 && r[6].y2==439);          /* portrait: 7 rows */
    assert(grid_place(c,8,480,320,r)==5 && r[4].y2==311);          /* landscape: 5 rows */
}
static void cutoff_drops_everything_after(void){   /* {12,1}x4, {12,4} (rows 4..7 > 7), then a {6,1} that would fit */
    grid_size_t c[6]={{12,1},{12,1},{12,1},{12,1},{12,4},{6,1}}; grid_rect_t r[6];
    assert(grid_place(c,6,320,480,r)==4);
}
static void tall_first_card_clamped(void){  /* Review Focus: calendar 12x6 in landscape (5 rows) must not vanish */
    grid_size_t c[1]={{12,9}}; grid_rect_t r[1];
    assert(grid_place(c,1,480,320,r)==1 && r[0].y2==311);
    assert(grid_place(c,1,320,480,r)==1 && r[0].y2==439);
}
static void garbage_sizes(void){ grid_size_t c[2]={{0,0},{200,1}}; grid_rect_t r[2];
    assert(grid_place(c,2,320,480,r)==2 && r[0].x2==18 && r[1].x2==319);   /* 0 -> 1 column; 200 -> 12 */
    assert(grid_place(c,0,320,480,r)==0);
}
```
- [ ] **Step 2: Run** `sh test/run.sh` after adding to `run.sh`: `gcc -std=c11 -Wall -Werror -I main main/grid.c test/grid_test.c -o /tmp/grid_test` + `/tmp/grid_test`. Expected: FAIL (`grid.h: No such file or directory`).
- [ ] **Step 3: Implement** `grid.h`/`grid.c`. Column edges: `x_start(col) = col * (W + GAP) / 12`, `x_end(col) = x_start(col) - GAP - 1` taken at the card's right edge column, so col 12 ends at `W - 1`. Row y: `y1 = r * (ROW_H + GAP)`, `y2 = (r + rows) * (ROW_H + GAP) - GAP - 1`. Algorithm (CSS-grid sparse auto-placement):
```
maxr = min(grid_max_rows(H), GRID_MAX_ROWS); occ[GRID_MAX_ROWS][12] = 0; pos = 0 (row-major cursor)
for each card i: cols = clamp(c.cols, 1, 12); rows = clamp(c.rows, 1, maxr)   /* clamp: Review Focus */
    for (p = pos;; p++): r = p / 12, c0 = p % 12
        if c0 + cols > 12: continue                    /* wrap */
        if r + rows > maxr: return i                   /* cut off: this card and all after it */
        if rect (r, c0, rows, cols) is free in occ: break
    mark occ; pos = r * 12 + c0 + cols; out[i] = geometry
return n
```
  `maxr == 0` -> return 0.
- [ ] **Step 4: Run** `sh test/run.sh` -> all pass (including the existing suites).
- [ ] **Step 5: Commit**
```bash
git add main/grid.h main/grid.c main/CMakeLists.txt test/grid_test.c test/run.sh
git commit -m "feat: pure HA grid placement with wrap and cut-off

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
```

---

### Task 2: Card level in the layout, grid sizes from HA

**Files:**
- Modify: `main/layout.h`, `main/layout.c`, `test/layout_test.c` (size pin), `test/run.sh`
- Create: `test/layout_grid_test.c`

**Interfaces:**
- Consumes: `GRID_*` from `grid.h` (Task 1).
- Produces (all behind `LAYOUT_GRID`, set by `-DLAYOUT_GRID=1` on the host and by `CONFIG_HA_SCREEN_BOARD_THINGPULSE_EPULSE_35` in the firmware via a block at the top of `layout.h`):
```c
#define LAYOUT_MAX_ROWS 16      /* LAYOUT_GRID; stays 4 otherwise */
#define LAYOUT_MAX_CARDS 16
typedef struct {
    uint8_t first;   /* index of its first item in layout_page_t.items */
    uint8_t n;       /* items of this card; 0 = empty spot (unsupported card) */
    uint8_t cols;    /* on-screen grid columns 1..12 (column_span already applied) */
    uint8_t rows;    /* whole grid rows >= 1 ("auto" already resolved) */
    layout_mask_t cond;
} layout_card_t;
/* layout_page_t gains: uint8_t ncards; uint8_t span; layout_card_t cards[LAYOUT_MAX_CARDS]; */
```
  Card sizes come from `grid_options.columns` (number | `"full"`) / `rows` (number | `"auto"`), else `layout_options.grid_columns`/`grid_rows` (4-column units, x3; `"full"` = 12), else the card type's default. Items of one HA card stay together in `cards[k]`.

- [ ] **Step 1: Write failing tests.** `test/layout_test.c`: `static void test_waveshare_layout_unchanged(void){ assert(sizeof(ha_layout_t) == 14036 && LAYOUT_MAX_ROWS == 4); }`. `test/layout_grid_test.c` (helper `parse_sections` as in `layout_test.c`; `P(l,i)` = `l.pages[0]`):
  - `defaults`: one section with tile, button, gauge, history-graph (3 entities), entities (3 entities), glance (6 entities), todo-list, picture-entity -> cards `{6,1} {6,2} {6,4} {12,5} {12,3} {12,3} {12,6} {6,4}`, `ncards == 8`, `cards[3].n == 3`, `cards[3].first == 3`, `cards[4].first == 6`, items contiguous (`first[k] == first[k-1] + n[k-1]`). Auto rows: entities `rows = ceil((16 + 40*n + GAP) / 64)` (n=1 -> 1, n=3 -> 3), glance `ceil((16 + 72*ceil(n/4) + GAP) / 64)` (n=6 -> 3).
  - `grid_options`: `{"type":"tile","entity":"sensor.a","grid_options":{"columns":12,"rows":2}}` -> `{12,2}`; `"columns":"full"` -> 12; `"rows":"auto"` on a tile -> default rows (1).
  - `grid_options_garbage` (Review Focus): columns `0`, `-3`, `"x"`, `null` -> default 6; `13` -> 12; `3.5` -> 3; rows `0`/`-1` -> default; rows `100` -> clamped to `GRID_MAX_ROWS`.
  - `layout_options_converted`: `{"layout_options":{"grid_columns":2,"grid_rows":3}}` -> `{6,3}`; `grid_columns:4` -> 12; `"full"` -> 12; `grid_options` wins when both exist.
  - `column_span`: `{"type":"grid","column_span":2,"cards":[tile, tile with grid_options columns 24, tile with "full"]}` -> `span == 2`, cols `3, 12, 12`; span 3 with columns 6 -> 2; span `0`/`"a"`/`9` -> 1/1/4 (clamped 1..4).
- [ ] **Step 2: Run** `sh test/run.sh` with the new `layout_grid_test` line (`gcc -std=c11 -Wall -Werror -DLAYOUT_HOST -DLAYOUT_GRID=1 -I main -I $J main/layout.c main/grid.c $J/cJSON.c test/layout_grid_test.c -lm -o /tmp/layout_grid_test`). Expected: FAIL (compile: no `cards`/`ncards`).
- [ ] **Step 3: Implement.** In `layout.h`: the detection block (`#if !defined(LAYOUT_GRID) && defined(ESP_PLATFORM)` include `sdkconfig.h`, define on `CONFIG_HA_SCREEN_BOARD_THINGPULSE_EPULSE_35`), `LAYOUT_MAX_ROWS` per `LAYOUT_GRID`, the struct above. In `layout.c`: `parse_card_body` keeps appending items as today; wrap each HA card so that `pg->cards[pg->ncards++] = {first = items before, n = items added, cols, rows, cond = mask}` (in `parse_card`, which already knows the item range and mask). Static `grid_size_for(card, type, n_items, span)` implements the table below and the garbage rules (numbers: `(int)` truncation; out of range or non-number -> default; columns scaled `ceil(cols / span)` except `"full"` = 12). Pinned defaults (columns x rows, from the HA frontend's `getGridOptions()`; entities/glance rows derived from entity count as in the tests): tile 6x1, entity 6x2, button 6x2, light 6x2, sensor(graph: line) 6x3, gauge 6x4, picture-entity/-glance 6x4, thermostat 6x7, clock 6x2, media-control 12x2, weather-forecast 12x4, history-/statistics-graph 12x5, calendar 12x6, todo-list 12x6, entities/glance 12xauto. Card titles are not drawn inside blocks, so auto height ignores them.
- [ ] **Step 4: Verify the table against the frontend.** Fetch `getGridOptions` of each card in `home-assistant/frontend` (`src/panels/lovelace/cards/hui-<type>-card.ts`, current release) and correct the table and the test values where they differ; note the frontend tag in a comment above the table. Run `sh test/run.sh` -> all pass.
- [ ] **Step 5: Commit** `feat: card level and HA grid sizes in the layout (ThingPulse)`.

---

### Task 3: Headings, empty spots, limits

**Files:**
- Modify: `main/layout.h` (`LAYOUT_HEADING` appended to `layout_kind_t`), `main/layout.c`, `test/layout_grid_test.c`

**Interfaces:**
- Produces: item kind `LAYOUT_HEADING` (item `name` = heading text, `icon` = its icon; its card is `{12,1}`); an unsupported or entity-less card -> a card with `n == 0` (an empty spot) of the size its `grid_options` give, else `{12,3}`; `layout_sanitize` accepts kinds up to `LAYOUT_HEADING`.

- [ ] **Step 1: Write failing tests** in `test/layout_grid_test.c`:
  - `heading_first_is_title`: `[HEAD("Climate"), TILE, TILE]` -> `title == "Climate"`, `ncards == 2`.
  - `heading_later_is_row`: `[TILE, HEAD("Lights"), TILE]` -> `ncards == 3`, `cards[1]` = `{n 1, cols 12, rows 1}`, `items[1].kind == LAYOUT_HEADING`, `items[1].name == "Lights"`, `title == ""`.
  - `heading_empty_skipped`: `[TILE, {"type":"heading"}]` -> `ncards == 1`.
  - `unsupported_keeps_spot`: `[TILE, {"type":"custom:foo-card","grid_options":{"columns":6,"rows":2}}, {"type":"markdown"}, TILE]` -> `ncards == 4`, `cards[1] == {n 0, cols 6, rows 2}`, `cards[2] == {n 0, cols 12, rows 3}`, items `== 2`; a tile without `entity` -> `{n 0}` spot too.
  - `conditional_spot_keeps_cond`: unsupported card inside `conditional` -> spot with the mask bit.
  - `item_cap_keeps_ranges` (Review Focus): entities card with 20 entities after one tile -> 16 items, `cards[1].n == 15`, nothing after; 17 tiles -> 16 cards; invariant helper `ranges_ok(&page)` (cards contiguous, `sum(n) == count`) holds for both.
- [ ] **Step 2: Run** `sh test/run.sh` -> FAIL (the new tests; headings still set `title`, unsupported cards still skipped).
- [ ] **Step 3: Implement** in `layout.c` (all `#if LAYOUT_GRID`; the non-grid paths stay byte-for-byte): in `parse_card_body` a heading with `pg->ncards == 0` (and no conditional wrapper) sets title/icon as today and adds no card; a later non-empty heading adds an item of kind `LAYOUT_HEADING` + card `{12,1}`; the `LOGW(... not supported, skipped)` and `card without entity` branches add an empty spot instead; the title of an entities/graph card only becomes the page title for card index 0 (today's rule limited to the first card). When `ncards == LAYOUT_MAX_CARDS` or an item would exceed `LAYOUT_MAX_ROWS`, skip the rest (log once). `layout_filter`'s exemption list gets `LAYOUT_HEADING`.
- [ ] **Step 4: Run** `sh test/run.sh` -> all pass; the existing `layout_test` (non-grid build) is unchanged.
- [ ] **Step 5: Commit** `feat: grid headings and empty spots for unsupported cards`.

---

### Task 4: Card-aware filter, visibility, sanitize

**Files:**
- Modify: `main/layout.c`, `test/layout_grid_test.c`

**Interfaces:**
- Consumes: Tasks 2-3 structs. Behaviour of the existing `layout_filter`, `layout_visible`, `layout_sanitize`, `layout_hash` under `LAYOUT_GRID`:
  - `layout_filter`: an item `keep()` rejects is removed from its card; the card stays as an empty spot when it has no items left (HA shows an error card there); a page without any item is dropped.
  - `layout_visible`: cards whose `cond` fails disappear (items with them); all pages hidden -> first page kept as it is; a page left without items is dropped. Done in place, no `layout_page_t` copy on the stack (a page is ~3.8 KB, the `ha` task has 8 KB).
  - `layout_sanitize`: `ncards <= LAYOUT_MAX_CARDS`, `1 <= span <= 4`, cards contiguous from item 0 and covering all `count` items, `cols` clamped 1..12, `rows` 1..`GRID_MAX_ROWS`, `cond` masked to used bits; violations -> `false` and `*l` zeroed (flash data is untrusted).

- [ ] **Step 1: Write failing tests**:
  - `filter_keeps_spot`: `[TILE a, TILE b, TILE c]`, `keep` rejects `b` -> `ncards == 3`, `cards[1].n == 0`, `count == 2`, `cards[2].first == 1`.
  - `filter_partial_card`: entities card (3 entities), `keep` rejects the middle one -> `cards[0].n == 2`.
  - `only_empty_spots_page_dropped` (Review Focus): a section of `[custom card, markdown]` -> `layout_parse` returns 0 pages for it; section 2 with a tile whose entity `keep()` rejects -> page dropped; if that was the only page `layout_filter` returns 0.
  - `visible_flows_up` (Review Focus): `[TILE a (cond bit0), TILE b, TILE c]`, mask 0 -> cards `b,c` only, `cards[0].first == 0`; place both variants with `grid_place`: with `a` visible `b` is at x 164, hidden `b` is at x 0; with 8 `{12,1}` cards in portrait the 8th (cut off) is kept once one card above is hidden. All hidden -> first page kept with all its cards.
  - `sanitize_rejects_corrupt`: each of: `ncards = 17`, `cards[0].first = 1`, `cards[1].first` overlapping, `sum(n) != count`, `span = 0` -> `false`; `cols = 0` and `cols = 40`, `rows = 0` -> clamped and `true`.
  - `hash_includes_cards`: changing one card's `cols` changes `layout_hash`.
- [ ] **Step 2: Run** `sh test/run.sh` -> FAIL.
- [ ] **Step 3: Implement** a static `page_compact(layout_page_t *pg, const bool *keep_item, const bool *keep_card)` used by both filter and visible (write index <= read index, then zero the tail); `layout_filter`'s keep check runs per item and sets `keep_item`; `layout_visible` sets `keep_card` from `cond & ~true_mask`. Extend `layout_sanitize` as above.
- [ ] **Step 4: Run** `sh test/run.sh` -> all pass.
- [ ] **Step 5: Commit** `feat: grid-aware layout filter, visibility and sanitize`.

---

### Task 5: Page blocks, text growth rule, fixture dashboard

**Files:**
- Create: `main/grid_page.h`, `main/grid_page.c` (whole file `#if LAYOUT_GRID`), `test/grid_page_test.c`, `test/fixtures/thingpulse_dashboard.json`
- Modify: `test/run.sh`, `main/CMakeLists.txt`

**Interfaces:**
- Consumes: `grid_place`, `layout_page_t` (Tasks 1-4).
- Produces:
```c
typedef struct { int16_t x1, y1, x2, y2; bool shown; } grid_block_t;
/* Block of every item of page pg (index = item index). Cards that are cut off: shown=false for their items.
 * Items of one card are stacked in its block (item i of n: height/n, the last takes the remainder).
 * Empty spots take their space but have no items. Returns the number of cards kept. */
int grid_page_blocks(const layout_page_t *pg, int screen_w, int screen_h, grid_block_t out[LAYOUT_MAX_ROWS]);
/* 0 = today's text size; 1 and 2 = larger steps when the block holds 1.5x / 2x what today's layout needs */
int grid_text_step(int block_w, int block_h, int need_w, int need_h);
/* only digits, space and . , - + % : / (the glyphs of the clock fonts the big steps use) */
bool grid_text_is_numeric(const char *s);
```

- [ ] **Step 1: Write failing tests** `test/grid_page_test.c`:
  - `page_blocks_stack_items`: history-graph card with 3 entities -> `{12,5}`; blocks 0..2 share x 0..319, heights 104/104/104 (`5*64-8 = 312`; 312/3 = 104), `y2` of the last == card `y2`.
  - `page_blocks_empty_spot_and_cutoff`: `[TILE, spot{6,2}, tile{6,1} x?]` -> spot takes space (next tile at `x 164`), no block for it; 8 full-width tiles in 320x480 -> items 0..6 `shown`, item 7 `!shown`.
  - `page_blocks_orientation_recut` (Review Focus): the same 8-tile page at 480x320 -> items 0..4 shown, 5..7 not; counts differ from portrait.
  - `text_step`: `need = (120, 64)`: `(156,56)->0`, `(320,56)->0`, `(156,184)->0`, `(320,120)->1` (>=96), `(320,128)->2`, `(320,184)->2`, `need_h == 0 -> 0`.
  - `numeric`: `"23.5"`, `"-1,2 %"`, `"12:30"` true; `"on"`, `"unavailable"`, `""`, `"2 kWh"` false.
  - `fixture`: parse `test/fixtures/thingpulse_dashboard.json` (one view, sections covering every card type with mixed `grid_options`, an old `layout_options` card, a heading first, a heading later, a `custom:` card, a conditional card, a `column_span: 2` section) with `-DLAYOUT_GRID=1`; assert page count, card count and the blocks of the first section in portrait (hand-computed in the test).
- [ ] **Step 2: Run** `sh test/run.sh` (new line builds `grid_page_test` with `layout.c grid.c grid_page.c cJSON.c`) -> FAIL (no `grid_page.h`).
- [ ] **Step 3: Implement.** `grid_page_blocks` builds a `grid_size_t[]` from `cards` (empty spots included), calls `grid_place`, then splits each kept card's rect over its items. `grid_text_step`: step 2 when `block_w >= 2*need_w && block_h >= 2*need_h`, step 1 when `>= 1.5x` (integer `*3/2`), else 0.
- [ ] **Step 4: Run** `sh test/run.sh` -> all pass. Fixture committed (it is also pasted into HA's raw dashboard editor in Tasks 10-14).
- [ ] **Step 5: Commit** `feat: page blocks and text-growth rule for the grid`.

---

### Task 6: Board selection in the build

**Files:**
- Create: `main/Kconfig.projbuild`, `sdkconfig.defaults.esp32c6`, `sdkconfig.defaults.esp32`, `tools/idf-thingpulse.sh`, `components/esp_bsp/thingpulse_epulse_35/bsp_board.h` (pins and constants only), `dependencies.lock.esp32`
- Modify: `sdkconfig.defaults` (remove `CONFIG_IDF_TARGET`), `sdkconfig` (regenerated), `components/esp_bsp/CMakeLists.txt`, `.gitignore` (`build-thingpulse/`, `sdkconfig.thingpulse`, `sdkconfig.thingpulse.old`), `main/CMakeLists.txt`, `main/idf_component.yml`
- Move: `components/esp_bsp/bsp_*.{c,h}` -> `components/esp_bsp/waveshare_c6_147/` (`git mv`; add `waveshare_c6_147/bsp_board.h` with `BSP_H_RES 172`, `BSP_V_RES 320`, `BSP_DRAW_LINES 50`, `BSP_BUTTON_GPIO GPIO_NUM_9`, `BSP_HAS_IMU 1`, `BSP_BIG_BSS` empty, `BSP_PANEL_GAP_X 34`)

**Interfaces:**
- Produces: `tools/idf-thingpulse.sh`:
```sh
#!/bin/sh
# ThingPulse build: own build dir, sdkconfig and component lock, so the Waveshare's stay untouched
exec idf.py -B build-thingpulse -D SDKCONFIG=sdkconfig.thingpulse -D DEPENDENCIES_LOCK=dependencies.lock.esp32 "$@"
```
  `bsp_board.h` (per board, found through the target's include dir): `BSP_H_RES`, `BSP_V_RES` (native portrait), `BSP_DRAW_LINES`, `BSP_BUTTON_GPIO`, `BSP_HAS_IMU`, `BSP_PANEL_GAP_X`/`_Y` (0 on ThingPulse), `BSP_BIG_BSS` (`EXT_RAM_BSS_ATTR` on ThingPulse), `BSP_BOARD_NAME`. ThingPulse values: 320, 480, 40, `GPIO_NUM_0`, 0.
  `sdkconfig.defaults.esp32`: `CONFIG_IDF_TARGET="esp32"` is implicit; set `CONFIG_HA_SCREEN_BOARD_THINGPULSE_EPULSE_35=y`, `CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y`, `CONFIG_PARTITION_TABLE_CUSTOM=y`, `CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.thingpulse.csv"` (file added in Task 9; until then point at `partitions.csv`), `CONFIG_ESP_CONSOLE_UART_DEFAULT=y`, `CONFIG_SPIRAM=y`, `CONFIG_SPIRAM_MODE_QUAD=y`, `CONFIG_SPIRAM_SPEED_40M=y`, `CONFIG_SPIRAM_USE_MALLOC=y`, `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=4096`, `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP=y`, `CONFIG_SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY=y`, `CONFIG_FREERTOS_HZ=1000`, `CONFIG_ESP_MAIN_TASK_STACK_SIZE=4096`. `sdkconfig.defaults.esp32c6` holds `CONFIG_IDF_TARGET="esp32c6"` only.
  `main/idf_component.yml`: `espressif/esp_lcd_touch_ft5x06` and `atanisoft/esp_lcd_ili9488` with `rules: [{if: "target == esp32"}]`.
  `components/esp_bsp/CMakeLists.txt`: `if(IDF_TARGET STREQUAL "esp32")` source/include dir `thingpulse_epulse_35` (REQUIRES `esp_lcd` `driver` `esp_lcd_touch_ft5x06` `esp_lcd_ili9488`) `else()` `waveshare_c6_147` with today's REQUIRES.

- [ ] **Step 1: Verification target (no unit test; build is the test).** Record the baseline: `idf.py build && cp build/lvgl_example.bin /tmp/ws-before.bin && ls -l /tmp/ws-before.bin`.
- [ ] **Step 2: Implement** the files above. `Kconfig.projbuild`: a `choice HA_SCREEN_BOARD` with `HA_SCREEN_BOARD_WAVESHARE_C6_147` (default, `depends on IDF_TARGET_ESP32C6`) and `HA_SCREEN_BOARD_THINGPULSE_EPULSE_35` (`depends on IDF_TARGET_ESP32`). Do the `git mv` in its own commit first so history follows the files; `main.c` keeps including `bsp_display.h` etc. unchanged.
- [ ] **Step 3: Run W.** `idf.py reconfigure && idf.py build` -> succeeds; `git diff --stat sdkconfig` shows only added `CONFIG_HA_SCREEN_*` lines; `build/lvgl_example.bin` within a few bytes of `/tmp/ws-before.bin` (nothing in the code changed).
- [ ] **Step 4: Run ThingPulse configure.** `tools/idf-thingpulse.sh set-target esp32 && tools/idf-thingpulse.sh reconfigure` -> exits 0 (the component manager fetches the two new components); `grep -E "CONFIG_IDF_TARGET=\"esp32\"|CONFIG_SPIRAM=y|CONFIG_HA_SCREEN_BOARD_THINGPULSE_EPULSE_35=y|CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y" sdkconfig.thingpulse` lists all four; `git status` shows `sdkconfig`/`dependencies.lock` untouched by this step.
- [ ] **Step 5: Commit** (`git add` the moved components, new files, regenerated `sdkconfig`) `build: board selection (Waveshare C6 / ThingPulse ESP32)`.

---

### Task 7: ThingPulse display, touch and boot

**Files:**
- Create: `components/esp_bsp/thingpulse_epulse_35/{bsp_display.c,bsp_display.h,bsp_touch.c,bsp_touch.h,bsp_i2c.c,bsp_i2c.h,bsp_spi.c,bsp_spi.h}`
- Modify: `main/main.c`, `main/screenshot.c`, `main/screenshot.h`, `sdkconfig.defaults.esp32`

**Interfaces:**
- Consumes: `bsp_board.h` (Task 6). Same function set as the Waveshare headers: `i2c_master_bus_handle_t bsp_i2c_init(void)` (SDA 23, SCL 22, port 0, internal pull-ups), `void bsp_spi_init(void)` (SPI2_HOST, SCLK 5, MOSI 18, MISO 19), `void bsp_display_init(esp_lcd_panel_io_handle_t*, esp_lcd_panel_handle_t*, size_t max_transfer_sz)` (CS 15, DC 2, RST 4, 27 MHz, `bits_per_pixel` 18 via `esp_lcd_new_panel_ili9488`, backlight untouched), `void bsp_display_brightness_init(void)` / `void bsp_display_set_brightness(uint8_t)` / `uint8_t bsp_display_get_brightness(void)` (LEDC low-speed timer 0 / channel 0 on GPIO 32, 10-bit, 5 kHz), `void bsp_touch_init(esp_lcd_touch_handle_t*, i2c_master_bus_handle_t, uint16_t xmax, uint16_t ymax, uint16_t rotation)` (`esp_lcd_touch_new_i2c_ft5x06`, `int_gpio_num = rst_gpio_num = -1`, address 0x38, swap/mirror flags in `bsp_board.h` as `BSP_TOUCH_SWAP_XY/MIRROR_X/MIRROR_Y`, start 0/0/0).
- `main.c`: replace `EXAMPLE_LCD_H_RES/V_RES/DRAW_BUFF_HEIGHT` and `BUTTON_GPIO` by `BSP_H_RES/BSP_V_RES/BSP_DRAW_LINES/BSP_BUTTON_GPIO`; `apply_rotation()` uses `esp_lcd_panel_set_gap` only when `BSP_PANEL_GAP_X`/`_Y` != 0 (Waveshare: today's 34/0 swap by orientation, unchanged); the unconditional `esp_lcd_panel_set_gap(..., 34)` calls in `app_lvgl_init` get the same guard; `.flags.buff_dma = true` stays, draw buffers in internal DMA RAM. `screenshot.c`: the body under `#if CONFIG_IDF_TARGET_ESP32C6`, else `screenshot_start()` is an empty function and the setters are no-ops (ESP32 has no USB-serial-JTAG; the dump over UART0 would take ~50 s).

- [ ] **Step 1: Implement** the BSP files and `main.c` edits. If the pinned `esp_lcd_ili9488` version's constructor signature differs from `esp_lcd_new_panel_ili9488(io, &panel_cfg, buffer_pixels, &panel)`, follow its header in `managed_components/`.
- [ ] **Step 2: Run W** (see Global). Waveshare code paths are textually unchanged apart from the macro names; confirm `build/lvgl_example.bin` is byte-identical or differs only by symbols (`cmp` may differ; sizes within 0.1 %).
- [ ] **Step 3: Build ThingPulse** `tools/idf-thingpulse.sh build` -> succeeds. Fix ESP32-only compile problems (C6-only includes) in place.
- [ ] **Step 4: Flash and observe** `tools/idf-thingpulse.sh -p /dev/cu.usbserial-59170087601 flash`, then the serial log: no panic/reboot loop; `bsp_display` init logged; PSRAM size line shows 4 MB. On the board: backlight on, colours correct (a red/green/blue element in the portal/loading screen is not swapped; the setup portal's HA-blue bar is blue), text sharp and not mirrored; touching the screen moves a press: swiping from the left edge opens the config panel, and taps hit the element under the finger (test all four corners). If touch is mirrored/swapped, set `BSP_TOUCH_*` in `bsp_board.h`. If colours are swapped, flip `CONFIG_LV_COLOR_16_SWAP` for the ESP32 only in `sdkconfig.defaults.esp32` (and rebuild: the `bg_*.c` images are byte-swapped for `=y`; if `=n` is needed, vendor the driver with its swap flipped instead). Press BOOT: the page changes (confirms GPIO 0). Try 40 MHz in `bsp_display_init`; keep it if the screen shows no noise.
- [ ] **Step 5: Note the BOOT behaviour** found here for Task 16's `docs/development.md` edit: on the ESP32 BOOT held while powering on enters the ROM downloader, so "hold BOOT at power-on opens the setup portal" does not work; the portal opens when settings are missing, or when BOOT is held starting ~1 s after reset (`main.c` samples it after display init, ~line 349).
- [ ] **Step 6: Commit** `feat: ThingPulse ILI9488 display, FT6236 touch and BOOT button`.

---

### Task 8: No IMU

**Files:**
- Modify: `main/main.c`, `components/esp_bsp/thingpulse_epulse_35/bsp_board.h` (already `BSP_HAS_IMU 0`)

**Interfaces:**
- Consumes: `BSP_HAS_IMU`. With `BSP_HAS_IMU == 0`: `imu_init()` is an empty function (no `bsp_qmi8658` include or poll timer); `s_auto_rot` and `s_motion_wake` are forced `false` after the NVS read and never written true by `ha_autorot_changed`/`ha_motion_changed` (lines ~5236/5255); the config panel does not show the "Auto-rotate" and "Wake on pick-up" toggles (`cfg_toggle` calls at ~4169-4170) and the orientation segment is always the fixed Portrait/Landscape one.
- A Waveshare whose QMI8658 does not answer keeps today's behaviour (the poll already retries); that path is untouched.

- [ ] **Step 1: Implement** with `#if BSP_HAS_IMU` around the includes, `imu_init`, `imu_poll`, and the two toggles.
- [ ] **Step 2: Run W**, then `tools/idf-thingpulse.sh build`.
- [ ] **Step 3: Flash ThingPulse; observe:** boot without I2C error spam beyond the touch bus; config panel's Display/Orientation page has no Auto-rotate / Wake on pick-up; choosing Landscape rotates the UI and touch still lands correctly in landscape (tap 4 corners); an HA `input_boolean.<board>_autorotate` (if present) turned on does nothing.
- [ ] **Step 4: Commit** `feat: ThingPulse has no IMU: hide auto-rotate and pick-up wake`.

---

### Task 9: Memory, big layout and the ThingPulse partition table

**Files:**
- Create: `partitions.thingpulse.csv`
- Modify: `main/cache_store.h`, `main/cache_store.c`, `main/layout_store.c`, `main/ha_client.c`, `main/main.c`, `sdkconfig.defaults.esp32`, `docs/development.md` (partition and cache notes; fix the stale "Layout cache in NVS (v6)" section: the layout lives in the `cache` partition, `VERSION` in `layout_store.c`)

**Interfaces:**
- Produces: `#define CACHE_LAYOUT_SLOT` / `CACHE_DATA_SLOT` in `cache_store.h` (C6: `0x4000` / `0x10000`, i.e. today's 2 x 16 KB / 2 x 64 KB; ESP32: `0x10000` / `0x18000`) and `AREA[]` built from them (`CACHE_LAYOUT` at 0, `CACHE_DATA` after it). `layout_store.c`: `_Static_assert(sizeof(ha_layout_t) + 20 <= CACHE_LAYOUT_SLOT, "layout does not fit its cache slot");` (C6: 14036 + 20 <= 16384; ESP32 ~51 KB <= 64 KB). `VERSION` stays 11: the size comparison (`n == sizeof`) already rejects blobs of the other layout.
- `partitions.thingpulse.csv` (8 MB, own table, flashed over USB the first time):
```
nvs,      data, nvs,     0x9000,   0x6000,
phy_init, data, phy,     0xf000,   0x1000,
ota_0,    app,  ota_0,   0x10000,  0x2A0000,
ota_1,    app,  ota_1,   0x2B0000, 0x2A0000,
icons,    data, 0x41,    0x550000, 0x250000,
cache,    data, 0x40,    0x7A0000, 0x50000,
otadata,  data, ota,     0x7F0000, 0x2000,
```
  (cache 0x50000 = layout 2 x 0x10000 + data 2 x 0x18000; the two OTA slots are 64 KB smaller than the Waveshare's to pay for it: the 2.5 MB C6 image shows what an app costs, the ESP32 image must fit with margin.)
- `BSP_BIG_BSS` on `s_layout` and `s_scratch` (`ha_client.c`), `s_layout` (`main.c`); `xTaskCreate(ha_task, ..., 8192 ...)` stack becomes `BSP_HA_STACK` (8192 / 12288); LVGL heap and big mallocs go to PSRAM through `SPIRAM_USE_MALLOC` (Task 6).

- [ ] **Step 1: Check the size budget before anything else:** `tools/idf-thingpulse.sh build && ls -l build-thingpulse/lvgl_example.bin`. The image must be <= 0x2A0000 - 5 % (about 2.5 MB). If not, drop unused `CONFIG_LV_FONT_*`/demo options in `sdkconfig.defaults.esp32` (the demos `CONFIG_LV_USE_DEMO_*` are not needed) before moving on; do not shrink `icons`.
- [ ] **Step 2: Implement** the files above; build W and ThingPulse.
- [ ] **Step 3: Run W** (also: `partitions.csv` byte-identical: `git diff --stat partitions.csv` empty).
- [ ] **Step 4: Flash ThingPulse (first USB flash, with the new table), observe:** log `Partition table` shows the new offsets; boot ok; `heap` lines (`ota.c heap_log`, or `esp_get_free_heap_size` in the diag log) show internal free heap > 60 KB after Wi-Fi + HA connect and PSRAM in use for the LVGL heap; point the board at a dashboard whose section has 12-16 items (the Task 5 fixture) and watch `cache: area 0: saved N bytes` (N ~ 14000-50000) then reboot with Wi-Fi off: the cached layout appears; no `too large` warning; the `ha` task logs no stack overflow after switching views and rotating five times.
- [ ] **Step 5: Commit** `feat: ThingPulse memory, partition table and bigger layout cache`.

---

### Task 10: Grid blocks in the UI, headings, tiles

**Files:**
- Modify: `main/main.c`

**Interfaces:**
- Consumes: `grid_page_blocks`, `layout_page_t.cards`, `LAYOUT_HEADING`.
- Produces (inside `main.c`, `#if LAYOUT_GRID`): `static grid_block_t s_blk[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS]` filled by `static void blocks_compute(void)` (called at the start of `create_pages()` and therefore after every rotation/new layout; origin y = `TOP_M` = 0, size = `SCR_W` x `SCR_H` - `BOTTOM_M`; the status line and page dots keep floating over the cards as today); `#define ITEM_SHOWN(pg,i)` (always true without `LAYOUT_GRID`); `graph_block(gi, a)` returns the item's `s_blk` rectangle under `LAYOUT_GRID` (else the portrait/landscape slots as today); `create_heading(page, pg, i)`: a `lv_font_latin_16` label (text colour `COL_SEC`) plus optional title icon, left aligned with `TEXT_PAD`, vertically centred in its 56 px block.
- Tiles (`LAYOUT_VALUES`, `value_pos`, `row_y`, `icon_place`, `name_max_w`, `page_names_update`): with `LAYOUT_GRID` the value/unit/name fonts are the portrait ones (`latin_36/22/16`) in every orientation, the value is centred in the block, the name below it; the icon sits left of the value as in portrait; a block shorter than 64 px shows value and unit only (name dropped) so a 1-row half-width tile stays legible.
- NULL-safety: every loop over `ROWS(pg)`/`LAYOUT_MAX_ROWS` and every callback in `main.c` that dereferences `s_val/s_unit/s_name/s_icon/...[pg][i]` tolerates NULL widgets for items that are not shown (cut off) or are headings: audit the sites from `grep -n "ROWS(pg)\|LAYOUT_MAX_ROWS" main/main.c` (e.g. `ui_refill` ~2581-2602, tap groups ~3200-3300, `page_names_update`, the config-panel loops ~4454/4485, `ha_*_changed` callbacks ~5455) and add `if (!ITEM_SHOWN(pg, i)) continue;` / NULL checks. `value_tap` on an empty spot or a cut-off area does nothing.

- [ ] **Step 1: Implement** the above (no new pure logic: the placement is covered by Tasks 1-5).
- [ ] **Step 2: Run W** (Waveshare must not change: `ITEM_SHOWN` is `1`, `graph_block` is the old function) and compare Waveshare screenshots (Global).
- [ ] **Step 3: Build, flash ThingPulse; in HA paste `test/fixtures/thingpulse_dashboard.json` as a new dashboard view** and select it on the board. Observe in portrait: a first-position heading is the status-line title and takes no row; two half-width tiles sit side by side with an 8 px gap, a third wraps; a later heading is a one-row full-width label; the custom card leaves a blank rectangle and the cards after it keep their place; the section with too many rows ends after the last row that fits completely, nothing partially drawn at the bottom; rotate to landscape (config panel): the same page re-cuts (fewer rows, cards that were cut come back/leave), no crash and no widget left behind in the serial log; tapping the blank spot and the bottom edge does nothing; toggle the HA `input_boolean` of the conditional card: the cards below move up. Page swipes, the page dots and the status line still work.
- [ ] **Step 4: Commit** `feat: draw HA grid blocks on the ThingPulse (tiles, headings, cut-off)`.

---

### Task 11: Text that grows with its block

**Files:**
- Modify: `main/main.c`, `tools/make_fonts.py` only if a size is missing

**Interfaces:**
- Consumes: `grid_text_step`, `grid_text_is_numeric` (Task 5). Ladders: value `latin_36` -> `clock_56` -> `clock_72` (digits/`.,-+%:/` only, so only used when `grid_text_is_numeric(text)`), unit `latin_22` -> `28` -> `36`, name `latin_16` -> `22` -> `28`; icon size `ICON_SIZE * 3/2` and `* 2` for steps 1/2 (icons are resampled bitmaps). Step per card from `grid_text_step(bw, bh, need_w, need_h)` with tile `need = (120, 64)`; computed in `create_pages`, stored in `static uint8_t s_step[LAYOUT_MAX_PAGES][LAYOUT_MAX_ROWS]`; a value whose text stops being numeric (e.g. `unavailable`) falls back to step 0 for that update.
- `make_fonts.py`: none of these sizes is new (`SIZES` has 22/28/36; `CLOCK_SIZES` has 56 and 72), so no regeneration unless the audit shows a missing glyph range.

- [ ] **Step 1: Implement** (text helpers `value_font(pg,i)`, `unit_font`, `name_font`; the existing `VFONT/UFONT/NFONT` macros become functions under `LAYOUT_GRID`).
- [ ] **Step 2: Run W**; ThingPulse build.
- [ ] **Step 3: Flash; observe** with the fixture's tile cards: a half-width tile (any height) keeps `36/22/16` text; a full-width 1-row tile keeps it; a full-width 2-row tile uses `clock_56`; a full-width 3+-row tile `clock_72`; icons grow with the text; a text state (`on`, `unavailable`) never uses the big font and never overflows; nothing exceeds 2x today's size; values that gain digits (`1234.5`) still fit their block or step down.
- [ ] **Step 4: Commit** `feat: tile text grows 2x when the block has room`.

---

### Task 12: Graphs, gauges

**Files:**
- Modify: `main/main.c`

**Interfaces:**
- Consumes: `graph_block`, `grid_text_step`. Graph block (`create_graph`, `graph_name_pos`, `graph_icon`): name top-left at `GRAPH_X/GRAPH_Y`, value under it, chart fills the remaining height of the *item* block; stacked items of one card (history-graph with 3 entities) are 104 px tall each in a `{12,5}` block and show name + value on one line when the block is < 90 px high; `HA_GRAPH_POINTS` (168) is re-derived from block width (`w/2`, as the doc says for crowded mode). Gauge (`create_gauge`, uses `s_landscape` at ~1828): arc diameter from `min(block_w, 2*block_h) - 2*TEXT_PAD`, `s_landscape` test replaced by "block wider than tall" in grid mode; value/name step per `grid_text_step` with need `(140, 120)`; half-width gauges keep today's text size.

- [ ] **Step 1: Implement**; **Run W** + compare Waveshare graph/gauge screenshots.
- [ ] **Step 2: Flash ThingPulse; observe** (fixture history-graph with 3 entities, sensor `graph: line`, statistics-graph, gauge half- and full-width): charts have no clipped axis labels, the line is inside the block, three stacked graphs are each readable, a full-width tall gauge has a bigger arc and bigger value, a half-width gauge looks like the Waveshare's at its size, no overlap with the status line when a graph is the first card.
- [ ] **Step 3: Commit** `feat: graphs and gauges fit grid blocks`.

---

### Task 13: Glance, entities, buttons

**Files:**
- Modify: `main/main.c`

**Interfaces:**
- `create_glance` (`if (s_landscape) { create_glance... }` at ~1962): in grid mode a glance card's items are laid out as cells in a row-flow inside the card block (4 cells per row, matching the 72 px/row of the auto-height rule in Task 2) instead of stacked as one item per slot; a cell is icon, state, name. `create_entity_row`: rows stacked in the block at 40 px each (the `ENTITIES` auto-height rule) with the name left and the state right. Buttons (`create_button`, `BTN_INSET`): inset computed against the grid block edges (not the screen edge): `l = blk.x1 <= 0 ? BTN_INSET : BTN_INSET / 2`... remains valid; label and state scale with `grid_text_step` (need `(120, 96)`); a 6x2 button is square-ish and centred.
- Because glance cells and entity rows are items of one card whose blocks Task 5 already stacks, the renderers read the *card* geometry through a helper `static bool card_block(int pg, int i, lv_area_t *a)` returning the union of its items' blocks (add it here).

- [ ] **Step 1: Implement**; **Run W** (+ Waveshare glance/entities screenshots).
- [ ] **Step 2: Flash ThingPulse; observe** (fixture glance with 6 entities, entities with 3 and 8 entities, buttons 6x2 and 12x2, button with `show_state:false`): glance shows 4 cells per row, the 5th/6th on the second row, none overlapping; entities rows are 40 px with state aligned right; entities beyond the block height are not drawn half; tapping a button toggles the entity and a tapped row/cell of a card below another card hits the right entity; tap flash/pending states work in both orientations.
- [ ] **Step 3: Commit** `feat: glance, entities and buttons fit grid blocks`.

---

### Task 14: Pictures, weather, calendar, todo, clock, thermostat, media, light, background

**Files:**
- Modify: `main/main.c`; `tools/make_bg.py` + `main/bg_dark.c`/`bg_light.c` only if zoomed backgrounds band

**Interfaces:**
- Per renderer, `graph_block` already gives the block; each one must draw sensibly at three sizes: half-width 156x120/248, full width 320x120/248, small 156x56. Required behaviours: picture (`create_picture`, fit contain/cover/fill into the block; name along the bottom hidden when the block is < 90 px high); weather (`WX_SIDE_WIDE` only when `w >= SCR_W - 2 * CARD_INSET`; forecast row only when the block is tall enough, columns as many as fit); calendar (month grid scales with the block; day/list views show as many events as fit, at least the date heading); todo (`todo_draw` shows as many items as fit, no half rows); clock (`clock_fits` picks the largest font that fits the block); thermostat (- / + buttons `TH_BTN` 44 px stay tappable in a 156 px block); media and light (name/title/artist ellipsised, light bar `LT_BAR_H` full block width minus margins).
- Background (`bg_dark`/`bg_light`, 320x320 centre crops, drawn centred): on the ThingPulse the image is zoomed to cover the 320x480 / 480x320 screen with `lv_img_set_zoom(img, 384)` (1.5x, 480 px); no new asset (a 480x480 pair would cost ~0.9 MB of the 2.6 MB slot). Regenerate with `tools/make_bg.py` (add a `SIZE` argument) only if the zoomed gradient visibly bands.
- Also here: config panel, notification banner, screensaver clock, update-mode screen and the setup/loading screens use `SCR_W`/`SCR_H`; check them at 320x480 and 480x320 and fix hard-coded 172/320/150/132 widths (update-mode label width 150 and bar 132 at ~line 258-263 scale with `SCR_W`).

- [ ] **Step 1: Implement**; **Run W** (+ Waveshare screenshots of picture/weather/calendar/todo/clock/thermostat pages unchanged).
- [ ] **Step 2: Flash ThingPulse; observe** each fixture card in half/full/small blocks in both orientations: nothing is clipped mid-glyph, no text over another, pictures load and keep aspect, calendar month grid fits, the thermostat +/- change the target and send after 1 s, the media buttons work, the background is smooth (look for banding on the dark theme gradient) and both themes switch; config panel pages scroll and every control is tappable; open the notification banner (set `input_text.<board>_notification`), the screensaver (`Settings`), and an OTA update screen (Task 15) at least once each.
- [ ] **Step 3: Commit** `feat: remaining card renderers, background and panels fit the 3.5" screen`.

---

### Task 15: OTA per board

**Files:**
- Modify: `main/ota.c`, `main/ota.h`, `main/config.h`
- Create: `test/ota_test.c`
- Modify: `test/run.sh`

**Interfaces:**
- Produces: `bool ota_image_chip_ok(const uint8_t *hdr, size_t n, uint16_t chip_id);` (pure: ESP image header is 24 bytes, magic `0xE9` at 0, `chip_id` little-endian u16 at offset 12; false when `n < 24` or magic wrong or id differs) and `HA_OTA_CHIP_ID` (`0x000D` = `ESP_CHIP_ID_ESP32C6` on the Waveshare, `0x0000` = `ESP_CHIP_ID_ESP32` on the ThingPulse). `ota_check`/update call it on the first bytes before writing and report "Wrong board image" instead of a generic failure (ESP-IDF's own header check in `esp_ota_end` stays on as the second line). `config.h`: `HA_OTA_URL` = `.../releases/latest/download/ha-screen.bin` for the Waveshare and `.../ha-screen-thingpulse.bin` for the ThingPulse (`#ifdef CONFIG_HA_SCREEN_BOARD_THINGPULSE_EPULSE_35`).

- [ ] **Step 1: Write failing tests** `test/ota_test.c`: a header built in the test (`0xE9` magic, chip id as little-endian u16 at offset 12; literals ESP32 `0x0000`, ESP32-C6 `0x000D`) is accepted for its own chip and rejected for the other; 23 bytes -> false; wrong magic -> false; header with chip id in the wrong endianness -> false.
- [ ] **Step 2: Run** `sh test/run.sh` (new line: `gcc ... -I main main/ota_image.c test/ota_test.c` — the pure function lives in a new `main/ota_image.c`/`.h` so it builds on the host without ESP headers; add them to `main/CMakeLists.txt`) -> FAIL.
- [ ] **Step 3: Implement** and wire into `ota.c`.
- [ ] **Step 4: Run** `sh test/run.sh` -> pass. **Run W**, then `tools/idf-thingpulse.sh build`; `grep -c thingpulse` in the two built binaries' strings: the ThingPulse build contains the `-thingpulse.bin` URL, the Waveshare's `ha-screen.bin` only.
- [ ] **Step 5: Observe on the ThingPulse** (after Task 16 produced a draft release or with a local server per `docs/development.md` "Testing OTA locally"): Firmware page "Check" says Up to date / available; serving the Waveshare `ha-screen.bin` from the ThingPulse's URL shows "Wrong board image" and does not reboot.
- [ ] **Step 6: Commit** `feat: per-board OTA URL and chip-ID pre-check`.

---

### Task 16: CI, releases, docs

**Files:**
- Create: `tools/package_release.sh`
- Modify: `.github/workflows/ci.yml`, `.github/workflows/release.yml`, `docs/development.md`, `README.md`

**Interfaces:**
- `tools/package_release.sh <waveshare|thingpulse> <dist-dir>`: copies/merges the board's build into `<dist-dir>` with the asset names: Waveshare `ha-screen.bin`, `ha-screen-full.bin` (`--chip esp32c6`), `bootloader.bin`, `partition-table.bin`, `ota_data_initial.bin` (names as today); ThingPulse `ha-screen-thingpulse.bin`, `ha-screen-thingpulse-full.bin` (`--chip esp32`, flashed at 0x0), `ha-screen-thingpulse-bootloader.bin`, `-partition-table.bin`, `-ota_data_initial.bin`; `mdi_icons.bin` once (shared). `release.yml`: after `idf.py build` for the Waveshare, `tools/package_release.sh waveshare dist`; then `tools/idf-thingpulse.sh build` (same `version.txt`, same secret-free env) and `tools/package_release.sh thingpulse dist`; `sha256sum` over everything. `ci.yml`: `test` job unchanged; `build` becomes a matrix `board: [waveshare, thingpulse]` (command `idf.py build` / `tools/idf-thingpulse.sh build`, artifact `firmware-<board>`).
- Docs: `development.md` gets "Boards" (the two builds, the table in Global), the ThingPulse first-time USB flash:
```bash
tools/idf-thingpulse.sh -p /dev/cu.usbserial-59170087601 flash        # from source
~/Library/Python/3.9/bin/esptool.py --chip esp32 -p /dev/cu.usbserial-59170087601 -b 460800 write_flash 0x0 ha-screen-thingpulse-full.bin   # from a release
```
  (`write_flash`, `write-flash` for esptool 5.x; if auto-reset fails hold BOOT, tap RST), the BOOT/portal difference (Task 7), the cache partition geometry (Task 9), the ThingPulse partition table and "OTA never changes the table", and the grid rules (flow, cut-off, headings, empty spots, `rows: auto`); `README.md` names both boards and says the ThingPulse follows HA's grid while the Waveshare keeps rows/columns.

- [ ] **Step 1: Verify locally** (the script is the test): `idf.py build && tools/idf-thingpulse.sh build && tools/package_release.sh waveshare /tmp/dist && tools/package_release.sh thingpulse /tmp/dist && ls /tmp/dist` lists exactly the ten asset names above plus `mdi_icons.bin` (11 files); `python3 -c "import yaml,sys; [yaml.safe_load(open(f)) for f in sys.argv[1:]]" .github/workflows/*.yml` passes; `xxd -s 12 -l 2 /tmp/dist/ha-screen-thingpulse.bin` is `0000`, the Waveshare's is `0d00`.
- [ ] **Step 2: Flash the merged image** to the ThingPulse with the esptool command above (proves `merge_bin` + offset 0x0 for ESP32); the board boots as in Task 9.
- [ ] **Step 3: Implement** the workflow and doc edits; the release workflow is exercised with a `v0.0.0-rc.1` pre-release tag on the branch (pre-releases are skipped by "latest"), assets checked in the GitHub UI, then the pre-release and tag are deleted.
- [ ] **Step 4: Run W + host tests** (`sh test/run.sh`); CI green on the PR (both build jobs).
- [ ] **Step 5: Commit** `ci: build and release both boards; docs for the ThingPulse`.

---

## Self-review

- **Spec coverage:** Board selection -> T6; display/touch/rotation/BOOT -> T7; no IMU -> T8; ESP32 PSRAM -> T6/T9; grid sizes/defaults/column_span -> T2; geometry/flow/cut-off -> T1; headings, empty spots, per-card blocks -> T3/T5/T10; visibility, "subscribe to all", recompute -> T4/T10; `rows: auto` -> T2; renderers in blocks and anti-goal text growth -> T10-T14; per-page limit and cache -> T2/T9; partition table -> T9; releases/OTA/chip check/CI -> T15/T16; background -> T14; builder's decisions (component, clock, buffers, bg, tests, flash procedure) -> T7/T14/T1-5/T16.
- **Consistency:** `grid_size_t`, `grid_rect_t`, `grid_block_t`, `layout_card_t{first,n,cols,rows,cond}`, `ITEM_SHOWN`, `s_blk`, `BSP_*` names match across tasks; the Waveshare size pin 14036 comes from `sizeof(ha_layout_t)` measured on the current tree.
- **Proportion:** code only for tests, signatures and the placement algorithm; hardware tasks carry observations instead of code.
