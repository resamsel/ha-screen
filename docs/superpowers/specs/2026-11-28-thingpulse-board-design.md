# Second board: ThingPulse ePulse Feather + 3.5" display — design

## Intent

A second, bigger ha-screen for a fixed spot in the house, next to the existing
Waveshare ESP32-C6-Touch-LCD-1.47. It shows the same HA dashboards, helpers,
notifications and OTA updates. The bigger screen is used to show **more per page**,
not bigger content: cards are laid out the way HA's sections view lays them out.

## Goals

- ha-screen builds and runs on the ThingPulse ePulse Feather with the 3.5"
  display/capacitive touch FeatherWing (V2.0.1, 2023-01-14).
- On that board, a page shows a dashboard section with HA's own card grid
  (`grid_options`, or each card type's default size), so several cards sit side
  by side.
- Both boards are built, released and updated over the air from one codebase.

## Non-goals

- No change to the Waveshare's look or behaviour: it keeps today's layout
  (rows stacked in portrait, columns in landscape) and ignores HA's grid.
- No vertical scrolling and no splitting a section over several pages.
- No new card types; cards the board can't draw today stay undrawn.
- No battery, SD card or speaker support on the ThingPulse (it is stationary).

## Anti-goals

- Content growing without limit to fill the bigger screen. Text starts at
  today's sizes and may grow to at most 2–3× today's size when the card's block
  has the room (e.g. a full-width tile or a tall gauge); a half-width tile keeps
  today's size. Icons scale with their text. Font sizes stay within the fonts
  built into the firmware (new, larger sizes are generated with
  `tools/make_fonts.py` where needed).
- A Waveshare board ever installing ThingPulse firmware, or the other way round.
- Existing Waveshare boards no longer finding their updates.

## Hardware (confirmed from the board and ThingPulse's own firmware)

| | ThingPulse | Waveshare (today) |
|---|---|---|
| Chip | ESP32-D0WD-V3, dual core 240 MHz | ESP32-C6 |
| Memory | 8 MB flash, 4 MB PSRAM (QSPI) | 8 MB flash, no PSRAM |
| Display | ILI9488, 320×480, SPI: SCLK 5, MOSI 18, MISO 19, CS 15, DC 2, RST 4, 27 MHz in ThingPulse's code | JD9853 172×320 |
| Backlight | GPIO 32, PWM | GPIO 23 |
| Touch | FT6236 at I²C 0x38, SDA 23, SCL 22, no INT/RST wired | AXS5106 |
| IMU | none | QMI8658 |
| Button | GPIO 0 (BOOT) — to verify | GPIO 9 |
| USB | CH343 USB-serial, console on UART0 | USB-Serial-JTAG |

Sources: the board's own boot log; ThingPulse `esp32-weather-station-touch`
(`platformio.ini`, `src/settings.h`, `src/display.h`).

## Approaches considered (for using the bigger screen)

1. **Grid of cards sized by the screen** — cards packed 2 columns × 4 rows in
   portrait, up to 8 per page. Moderate change, independent of HA. Not chosen.
2. **More full-width rows** — simplest, but wastes width and doesn't work in
   landscape. Dropped.
3. **Follow HA's grid** — each card takes the columns/rows HA gives it, so the
   board matches what the user sees in HA. Most work (every card renderer must
   draw into an arbitrary block), most faithful. **Chosen by the user.**

Overflow (a section taller than the screen): the user chose **cut off after the
last row that fits completely; cards below it are dropped as if they weren't
there** (no scrolling, no continuation page).

## Design

### Board selection (build time)

- A Kconfig choice `HA_SCREEN_BOARD` = `WAVESHARE_C6_147` (default) or
  `THINGPULSE_EPULSE_35`, plus per-board `sdkconfig.defaults.<target>` files
  (`sdkconfig.defaults.esp32c6`, `sdkconfig.defaults.esp32`) so
  `idf.py set-target esp32` yields a working ThingPulse config.
- `components/esp_bsp/` gets one pin/driver header per board behind that choice;
  `main.c` keeps calling the same `bsp_*` functions.
- ESP32 build: PSRAM on (`CONFIG_SPIRAM`), LVGL heap and draw buffers in PSRAM
  where DMA allows, console on UART0.

### Display and touch drivers (ThingPulse)

- Display: an `esp_lcd` ILI9488 driver (e.g. `atanisoft/esp_lcd_ili9488` from
  the component registry). ILI9488 over SPI takes 18-bit pixels only; the driver
  converts LVGL's RGB565. Backlight PWM on GPIO 32 through the existing
  `bsp_display_set_brightness`.
- Touch: `espressif/esp_lcd_touch_ft5x06` (covers FT6236) on the existing I²C
  bus, polled (no INT pin). Rotation/mirroring matched to the panel.
- Rotation: `apply_rotation()` only applies the Waveshare's 34 px gap on that
  board; the ILI9488 needs no gap.
- No IMU: `imu_init` tolerates a missing QMI8658; Auto-rotate and motion-wake
  are hidden in the config panel on a board without one.
- BOOT button GPIO comes from the board header.

### HA grid layout (ThingPulse only)

- `layout.c` additionally stores each card's grid size: `grid_options.columns`
  (number, or `"full"` = whole section width) and `grid_options.rows` (number or
  `"auto"`); the older `layout_options.grid_columns` / `grid_rows` (4-column
  units) are converted. Missing values take HA's default for that card type
  (taken from the HA frontend's `getGridOptions()` of each card). Section
  `column_span` is read too.
- Grid geometry: 12 columns across the screen width; row height 56 px and gap
  8 px as in HA (so ~7 rows in portrait 320×480, ~4–5 in landscape 480×320).
  A section with `column_span` > 1 still maps its full width onto the screen
  width (its 24/36 columns scale to the 12-column screen).
- Placement: cards are placed in order, left to right, wrapping to the next row
  when a card's columns don't fit — the same flow HA uses. `rows: auto` cards
  (entities, glance, todo, heading) get the height their content needs, in whole
  rows.
- Headings *(builder's call, confirmed in review)*: a heading card in first
  position is the page title (status line) and takes no grid row. Any later
  heading takes a full-width row, one grid row tall, drawn as a small label
  (title font, left-aligned) — as in HA, where every heading occupies a row.
- One grid block per **HA card** *(call)*. Cards that are split into several
  `layout_item_t` today (history-/statistics-graph, entities, glance) keep that
  split *inside* their block: e.g. a history-graph with three entities shows
  three stacked graphs in its one block, as the board draws them today. This
  needs a card level above the items in `ha_layout_t` (card → its items, grid
  size, block).
- Cut-off: once a card's bottom would go past the screen bottom, that card and
  everything after it in the section are dropped.
- When placement runs *(call)*: placement and cut-off are a pure function of
  (cards, their visibility, orientation, screen size) and are recomputed
  whenever one of these changes. Hidden cards take no space, as in HA, so cards
  below move up and cut-off cards can come back. To keep the data flow simple,
  the board subscribes to **all** cards of a section (up to the per-page limit),
  not only the visible ones; cut-off only decides what is drawn.
- `rows: auto` heights *(call)*: computed from the card's configuration
  (number of entities/cells), not from live data, so a todo list doesn't move
  the cards below it; a todo-list card gets HA's default height and shows as
  many items as fit.
- Each kept card gets its block (`lv_area_t`); every card renderer already draws
  into a block (tiles, graphs, gauges, buttons, …) and is checked/adjusted to
  draw sensibly into a half-width or small block.
- Unsupported cards (`custom:*`, `logbook`, …) keep their spot empty, so the
  cards after them stay where HA puts them.
- Per-page limit (`LAYOUT_MAX_ROWS`, now 4 items) goes up on the ThingPulse
  (e.g. 16 items), with the per-item arrays sized for it (in PSRAM where
  large); on the Waveshare it stays 4.
- Layout cache *(call)*: a larger `ha_layout_t` no longer fits the 16 KB cache
  slot. The ThingPulse gets its own partition table with a bigger `cache`
  partition (it is flashed over USB the first time anyway); the Waveshare's
  table stays unchanged.

### Releases and OTA

- The release workflow builds both boards. The Waveshare keeps the asset names
  `ha-screen.bin` / `ha-screen-full.bin`, so boards in the field keep updating.
  The ThingPulse gets `ha-screen-thingpulse.bin` / `ha-screen-thingpulse-full.bin`
  (merged with `--chip esp32`). `HA_OTA_URL` is per board.
- Icons (`mdi_icons.bin`) are shared. Partition tables: the Waveshare's is
  unchanged; the ThingPulse has its own (bigger `cache`, see above). OTA never
  changes the partition table, so each board keeps the one it was first
  flashed with.
- OTA refuses an image whose chip ID doesn't match (ESP-IDF's image header check
  already does this; keep it on).
- CI builds both targets.

### Background images

The 320×320 `bg_dark` / `bg_light` are regenerated for 320×480 (and landscape)
on the ThingPulse with `tools/make_bg.py`, or tiled/stretched if that looks fine.

## Left to the builder

- Exact HA default grid size per card type (read from the HA frontend source).
- Which ILI9488 component and SPI clock (start at 27 MHz, try 40 MHz).
- Draw buffer size/placement for acceptable speed with 18-bit SPI.
- Whether the background is regenerated or tiled.
- How unit tests cover the grid placement and cut-off (`test/layout_test.c`
  fits; the layout is pure C).
- First-time USB flash procedure for the ThingPulse in `docs/development.md`.
