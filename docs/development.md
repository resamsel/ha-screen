# Development notes

Things that aren't obvious from the code.

## Host tests

The parser (`main/layout.c`), the calendar event parser (`main/cal_parse.c`), name shortening
(`main/names.c`) and the time-zone table (`main/tz.c`) build and run on the host without the board:

```bash
docker run --rm -v "$PWD":/project -w /project espressif/idf:v5.3.2 sh test/run.sh
```

Add a case to `test/layout_test.c` or `test/names_test.c` for every parser or naming fix.

## Screenshot regression tests

`test/e2e/test_screenshots.py` compares every main page and config screen of the flashed board with
reference images in `test/e2e/references/` (named by screen, size and theme; 1 % of the pixels may
differ). Write the references once on a known-good build, review them and commit:

```bash
pytest test/e2e/test_screenshots.py --port <port> --update-references
```

Regions that change by themselves (clock, live values) go in `test/e2e/references/masks.json`.
Without a reference a test is skipped; a mismatch writes the screenshot and a diff to
`test/e2e/out/` (git-ignored).

## Boards

| | Waveshare ESP32-C6-Touch-LCD-1.47 | ThingPulse ePulse Feather + 3.5" wing | Waveshare ESP32-C6-Touch-AMOLED-1.8 | Waveshare ESP32-S3-ePaper-1.54 |
|---|---|---|---|---|
| Build | `idf.py build` | `tools/idf-thingpulse.sh build` | `tools/idf-amoled.sh build` | `tools/idf-epaper.sh build` |
| Build dir / sdkconfig / lock | `build/`, `sdkconfig`, `dependencies.lock` | `build-thingpulse/`, `sdkconfig.thingpulse` (git-ignored), `dependencies.lock.esp32` | `build-amoled/`, `sdkconfig.amoled` (git-ignored), `dependencies.lock.amoled` | `build-epaper/`, `sdkconfig.epaper` (git-ignored), `dependencies.lock.esp32s3` |
| Board code | `components/esp_bsp/waveshare_c6_147/` | `components/esp_bsp/thingpulse_epulse_35/` | `components/esp_bsp/waveshare_c6_amoled_18/` | `components/esp_bsp/waveshare_s3_epaper_154/` |
| Partition table | `partitions.csv` | `partitions.thingpulse.csv` | `partitions.amoled.csv` (16 MB) | `partitions.thingpulse.csv` (8 MB) |
| Layout | stacked, 12 pages | card grid, 12 pages | card grid, 4 pages | stacked, 12 pages |
| Release assets | `ha-screen.bin`, `ha-screen-full.bin` | `ha-screen-thingpulse.bin`, `ha-screen-thingpulse-full.bin` | `ha-screen-amoled.bin`, `ha-screen-amoled-full.bin` | `ha-screen-epaper.bin`, `ha-screen-epaper-full.bin` |
| Console / screenshots | USB-Serial-JTAG | UART0 at 1 Mbaud (`tools/screenshot.py <port> out.png --baud=1000000`) | USB-Serial-JTAG | USB-Serial-JTAG |

The board is a build-time choice (`HA_SCREEN_BOARD` in `main/Kconfig.projbuild`), picked by the
target: `sdkconfig.defaults.esp32` sets everything the ThingPulse needs. The AMOLED 1.8 shares the
C6 with the LCD-1.47, so its wrapper adds `sdkconfig.defaults.amoled`, which picks it. The builds
share `managed_components/`, which the component manager swaps on each switch (slow, harmless);
the component manager can't read the board choice, so every C6 build fetches the AMOLED's drivers
too (`main/idf_component.yml`), and `components/esp_bsp` requires both C6 boards' drivers (its
requirements are read before the sdkconfig exists); only the sources follow the board.
`tools/package_release.sh <waveshare|thingpulse|amoled|epaper> <dir>` writes a board's release files.

**ThingPulse first flash** (the factory firmware is gone afterwards; save it first with
`esptool.py read_flash 0 0x800000 backup.bin`):

```bash
tools/idf-thingpulse.sh -p /dev/cu.usbserial-XXXX flash        # from source
esptool.py --chip esp32 -p /dev/cu.usbserial-XXXX -b 460800 write_flash 0x0 ha-screen-thingpulse-full.bin   # from a release
```

At 921600 baud the console comes out garbled through the wing's CH343 on macOS; 1 Mbaud works.
Monitor with `idf.py -B build-thingpulse -p <port> -b 1000000 monitor`. On the ESP32, BOOT
held at power-on starts the ROM downloader, so the setup portal is opened by holding BOOT about
1 s after a reset. OTA updates only replace the app: each board keeps the partition table it
was first flashed with. An image for the other chip fails on the first write ("Wrong board
image") before anything is switched.

**ESP32-S3-ePaper-1.54** (issue #111): 200x200 black/white e-paper, no touch. The BSP puts the
panel behind the esp_lcd interface: LVGL still renders RGB565, `draw_bitmap` thresholds it into a
1-bit frame, and a task sends it with a partial refresh once drawing has been quiet for 150 ms;
every 30th refresh is a full one (flashes, clears ghosting). Grey shades become black or white,
so low-contrast colours can vanish. BOOT steps to the next page, PWR to the previous one; GPIO 17
is driven high at boot so the board stays on from its battery. `sdkconfig.defaults.esp32s3`
(picked by the target) sets the board; first flash with `tools/idf-epaper.sh -p /dev/cu.usbmodem-XXXX flash`.

**AMOLED 1.8 first flash** (save the factory firmware first:
`esptool.py read_flash 0 0x1000000 backup.bin`):

```bash
tools/idf-amoled.sh -p /dev/cu.usbmodem-XXXX flash        # from source
esptool.py --chip esp32c6 -p /dev/cu.usbmodem-XXXX -b 460800 write_flash 0x0 ha-screen-amoled-full.bin   # from a release
```

Both C6 images pass the OTA chip check, so an LCD-1.47 image would install on the AMOLED and the
other way round; only the per-board OTA URL keeps them apart.

**AMOLED 1.8 display**: two variants, told apart by the touch controller at boot (V2: CST820 at
0x15 with a CO5300 panel; V1: FT3168 at 0x38 with an SH8601). Both panels speak the same QSPI
protocol, so the SH8601 driver runs both with each one's init commands; the CO5300's picture sits
16 px into its RAM. Panel and touch resets go through the TCA9554 IO expander, brightness is the
panel's 0x51 command (no backlight). The panels take only areas that start and end on even pixels
(`BSP_EVEN_AREAS`: an LVGL rounder in `main.c`) and can't swap x and y, and LVGL 8's software
rotation flushes odd-height stripes, so `bsp_display.c` hands LVGL a panel handle that turns each
area into a buffer of its own (so LVGL gets one draw buffer, not two). No PSRAM: the grid
layout's static buffers limit it to 4 pages (`HA_SCREEN_MAX_PAGES`) and the draw buffer to 20
lines.
The screen is dense (~320 ppi) and has rounded corners: `BSP_UI_SCALE` (140 %) makes the
config panel's and dashboard chooser's text and rows bigger. Cards still fill the screen to its
edges, but a card in a corner keeps its text and controls clear of the arc (`BSP_CORNER_R`, the
radius; only as far as the arc reaches at its first or last text row), and `BSP_CORNER_PAD` moves
the status icons, page title and config header in from the corners (all 0 / 100 % on the other boards). V1 is untested.

**ThingPulse display**: the ILI9488 takes 18-bit pixels over SPI; its driver converts RGB565,
but expects native byte order while LVGL renders swapped (`CONFIG_LV_COLOR_16_SWAP`, which the
images in `main/` are made for), so `bsp_display.c` swaps each flushed buffer back first.

**Grid layout** (`main/grid.c`, `main/grid_page.c`, `LAYOUT_GRID` in `main/layout.c`): see the
README's "ThingPulse and AMOLED 1.8: HA's card grid". Default card sizes are HA's `getGridOptions()` per card
(frontend 20261028.8, noted in `layout.c`); check them when HA changes its cards.

## Flashing without a global esptool

The firmware only needs `esptool` on the host. Either `brew install esptool`, or use a
throwaway virtualenv:

```bash
python3 -m venv /tmp/esp && /tmp/esp/bin/pip install esptool
/tmp/esp/bin/esptool.py --chip esp32c6 -p $(ls /dev/cu.usbmodem* | head -1) -b 460800 write_flash \
  0x0 bootloader.bin 0x8000 partition-table.bin 0x10000 lvgl_example.bin \
  0x570000 main/mdi_icons.bin 0x7f0000 ota_data_initial.bin
```

esptool 4.x spells it `write_flash`, 5.x `write-flash`. The files are in `build/` (and
`build/bootloader/`, `build/partition_table/`), or in a release / the CI `firmware` artifact.

## Flash layout and OTA updates

`partitions.csv`: two app slots (`ota_0`, `ota_1`, 2.75 MB each), the icon blob in its own
`icons` partition (`main/mdi_icons.bin`, mapped by `icons_init()`; not part of the app so the app
fits a slot), the `cache` and `otadata`. NVS stays where it was, so a board keeps its settings.

- **First time on this layout** (boards from before issue #14 had one 6 MB `factory` app): flash
  everything over USB once, as above. After that, updates go over the air.
- **USB flashing later**: writing only the app to `0x10000` doesn't run it when the board last
  updated into `ota_1`; also write `ota_data_initial.bin` to `0x7f0000` (AMOLED 1.8: `0xab0000`;
  resets to `ota_0`).
- **Icons** come with an update: after writing a new app, *Update* streams the release's
  `mdi_icons.bin` (next to `ha-screen.bin`) and compares it with the `icons` partition; only if
  it differs is it downloaded again and written (no RAM for 2.3 MB, so two passes). The magic
  `MDI1` is written last, so an interrupted write leaves the board without icons rather than
  with garbage; *Update* on the same app version then repairs a missing/broken blob. A failed
  icon download still restarts into the new app.
- **Update**: the panel's Firmware page shows the running version; *Update* pauses the HA
  client and reads the header of `releases/latest/download/ha-screen.bin` (`HA_OTA_URL`). Same
  version (and valid icons): "Up to date". Otherwise it restarts into **update mode**: before
  the UI and the HA client start, `ota_run_pending()` brings up Wi-Fi only, downloads the app
  into the other slot and the icons, stores the outcome in NVS (shown on the Firmware page)
  and restarts. Why: with `CONFIG_MBEDTLS_DYNAMIC_BUFFER` the 16 KB TLS record buffer is
  allocated again for every record; on the running dashboard the largest free block is
  ~33 KB and other allocations split it within seconds, so a 4.6 MB download fails
  (`alloc(16749 bytes) failed`). In update mode the largest block is ~139 KB. The flag is
  erased before the download starts, so a crash there can't loop. Versions are only compared for
  equality, so a board on a dev build always installs the latest release.
- **Update from HA** (issue #109): `input_text.<name>_ota_version` (created with the other helpers,
  `HELPERS_VERSION` 9) is subscribed live like the notification helper. `ha_ota()` in `main.c` turns
  the value into a URL with `ota_ref_url()` (`main/ota_ref.c`, host-tested: a tag becomes the
  release's `HA_OTA_ASSET`, a full URL must be https on GitHub's hosts), empties the helper and runs
  the same `ota_start()` path as the Firmware page. Failures and the update-mode result go to
  `sensor.<name>_firmware`'s `last_update` attribute (`ha_client_set_ota_result`).
- **Rollback**: a new image is on trial until it has run `HA_OTA_CONFIRM_MS` (60 s); a crash,
  watchdog or reset before that boots the previous image again.
- **Testing OTA locally**: add `CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP=y`, point `HA_OTA_URL` at
  `http://<mac>:8765/ha-screen.bin`, give two builds different `version.txt` contents and
  serve one (plus `mdi_icons.bin`) with `python3 -m http.server 8765`.

## Generated assets

- `tools/make_bg.py` downscales the dark/light background images to the screen size.
- `tools/make_fonts.py` generates `main/fonts/*.c` from LVGL's bundled Montserrat
  (needs Pillow; run from the repo root after a build has fetched `managed_components/`).
  - `lv_font_latin_12/14/16/22`: LVGL's built-in fonts are ASCII only, so umlauts, ß, µ, °
    in HA names and units would not show. These add Latin-1 and fall back to the built-in
    font for the `LV_SYMBOL_*` icons. Line height/baseline copy the built-in fonts, so
    layouts don't shift.
  - `lv_font_clock_24…72`: digits, space and `:` only, for the clock card. The clock picks
    40/56/72 px for small/medium/large and steps down proportionally when the block is too
    small, so small stays smaller than medium.
  - `npm lv_font_conv` is not used on purpose; the Pillow script needs no extra download.

## Layout and data cache

The parsed `ha_layout_t` and the last card data are kept in the `cache` partition
(`main/cache_store.c`): two areas (layout, data) of two slots each, the newest valid slot wins.
The layout blob is tagged with `VERSION` in `main/layout_store.c`. **Bump it whenever
`ha_layout_t` or `layout_item_t` changes**; a blob of another size is rejected anyway.

Slot sizes per board (`cache_store.h`): Waveshare 2 x 16 KB layout + 2 x 64 KB data in its
192 KB `cache`; ThingPulse 2 x 64 KB + 2 x 96 KB in a 320 KB `cache` (`partitions.thingpulse.csv`,
OTA slots 2.625 MB each). A static assert in `layout_store.c` fails the build when the
layout outgrows its slot.

## ThingPulse memory

The ESP32 has ~250 KB internal RAM for everything. What keeps it working
(`sdkconfig.defaults.esp32`, `bsp_board.h`):
- Big static arrays (`ha_layout_t` copies, per-item tables) are `BSP_BIG_BSS` = PSRAM.
- `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL=0`: every `malloc` (LVGL objects too) may come from
  PSRAM; with the default 4 KB all LVGL objects took internal RAM and the WebSocket task
  could no longer get a stack.
- Wi-Fi code runs from flash (`CONFIG_ESP_WIFI_IRAM_OPT=n`, IRAM was 844 bytes short), fewer
  static Wi-Fi RX buffers, TLS buffers in PSRAM.
- The board logs `internal heap free N, largest M` when Wi-Fi comes up (~69 KB / 40 KB).

`layout_sanitize` must not change fields that go into the hash, or the cached layout never
matches the fetched one and the UI rebuilds every minute.

## LVGL pitfalls

- `LV_LABEL_LONG_DOT` only shortens with "…" when the label has a fixed height of one
  line; with auto height it wraps into the value below.
- Charts: when `point_cnt >= width`, LVGL 8 switches to "crowded mode", which draws without
  antialiasing and sends no draw-part events (so no fill under the line). Charts use
  width/2 points and resample the history to that.
- The fill under the line is drawn in `LV_EVENT_DRAW_PART_BEGIN` with `lv_draw_polygon`.

## UI code (`main/main.c`)

- Blocks are addressed with `GI(pg, i)`; `graph_block()` gives their geometry (stacked in
  portrait, side by side in landscape).
- Helpers must not change the shared `s_gi` index; index directly. A helper that did put
  labels into the wrong block.
- Rebuilds keep the current page when it still exists.

## Testing dashboard changes

To try a card type on the real dashboard (`esp32-c6-dev/main`), back up the view's config
first, edit, check the serial log (115200 baud) and the screen, then restore and compare
the restored config with the backup. The board picks up changes within 60 s, or at once
with the refresh button.

## Versions and releases

The version is the git tag, [semver](https://semver.org) with a `v`: `v1.2.0`.

- **Dev builds** take it from `git describe` (`v1.2.0-3-gabc1234`, `-dirty` with local changes;
  the commit hash before the first tag). CI checks out the history for that.
- **Releases**: tag a commit on `main` and push the tag:

  ```bash
  git tag -a v1.2.0 -m "v1.2.0" && git push origin v1.2.0
  ```

  `.github/workflows/release.yml` checks the tag, builds with it as the version (`version.txt`)
  with no Wi-Fi/HA defaults compiled in, and publishes a GitHub release with notes generated
  from the merged PRs. Boards pick it up with *Update*.
- **Pre-releases**: a suffix (`v1.2.0-rc.1`) publishes a pre-release. `releases/latest` skips
  it, so boards don't; install it by USB to try it.
- **Bump**: patch for fixes, minor for features, major when boards need a USB flash again (a
  partition layout change; OTA can't change the partition table).

Release assets:

| File | What |
|------|------|
| `ha-screen.bin` | the app; what *Update* installs, USB at `0x10000` |
| `mdi_icons.bin` | the icons partition; *Update* writes it too, USB at `0x570000` |
| `bootloader.bin`, `partition-table.bin`, `ota_data_initial.bin` | USB at `0x0`, `0x8000`, `0x7f0000` |
| `ha-screen-full.bin` | everything in one image, USB at `0x0`. **Erases the board's settings** (Wi-Fi, HA, name): for a new board or a recovery; to keep settings flash the files above |
| `SHA256SUMS` | checksums |

The offsets above are the LCD-1.47's (`partitions.csv`). The other boards have their own
`<prefix>-` files and offsets: ThingPulse icons `0x550000`, otadata `0x7f0000`
(`partitions.thingpulse.csv`); AMOLED 1.8 icons `0x810000`, otadata `0xab0000`
(`partitions.amoled.csv`). When in doubt, flash `<prefix>-full.bin` at `0x0`, or use the build's
`flash_args`.
