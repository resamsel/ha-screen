# Boards: specs and internal RAM

Three boards, one firmware tree (build and flash: `docs/development.md`, "Boards").
Rows marked **repo** come from this repository (partition tables, sdkconfig, BSP code);
rows marked **vendor** are the manufacturer's spec, not checked against the code.

## Specs

| | Waveshare ESP32-C6-Touch-LCD-1.47 | ThingPulse ePulse Feather + 3.5" FeatherWing | Waveshare ESP32-C6-Touch-AMOLED-1.8 |
|---|---|---|---|
| SoC (repo) | ESP32-C6 | ESP32-D0WD-V3 | ESP32-C6 |
| CPU (vendor) | 1x RISC-V, up to 160 MHz | 2x Xtensa LX6, up to 240 MHz | 1x RISC-V, up to 160 MHz |
| Internal SRAM (vendor) | 512 KB (452 KB usable by the app linker script) | 520 KB | 512 KB (452 KB usable) |
| PSRAM (repo) | none | 4 MB, quad, 40 MHz | none |
| Flash (repo) | 8 MB | 8 MB | 16 MB |
| OTA slots (repo) | 2 x 2.75 MB | 2 x 2.625 MB | 2 x 4 MB |
| Display (repo) | 1.47" LCD 172x320, JD9853 | 3.5" LCD 320x480, ILI9488 | 1.8" AMOLED 368x448, QSPI, CO5300 (V2) / SH8601 (V1) |
| Touch (repo) | capacitive, AXS5106 | capacitive, FT6x36 | capacitive, CST820 (V2) / FT3168 (V1) |
| IMU (repo) | QMI8658 | none | QMI8658 |
| microSD | repo: driver present (`bsp_sdcard.c`), unused by the app | not in the code | vendor: slot, no driver here |
| Battery | repo: voltage reading (`bsp_battery.c`) | vendor: LiPo charger on the Feather | vendor: LiPo with PMU, no driver here |
| I/O expander (repo) | none | none | TCA9554 (panel and touch resets) |
| Other onboard (vendor, unused) | RGB LED | USB-UART bridge | RTC, audio codec with mic and speaker |
| Wireless (vendor) | Wi-Fi 6, BLE 5, 802.15.4 | Wi-Fi 4, BT classic + BLE | Wi-Fi 6, BLE 5, 802.15.4 |
| BOOT GPIO (repo) | 9 | 0 | 9 |
| Max pages (repo) | 12 | 12 | 4 |
| Page layout | cards stacked in portrait | HA card grid | HA card grid |

Memory in one line: only the ThingPulse has PSRAM, so the AMOLED (most flash, no PSRAM) is capped
at 4 pages; the LCD-1.47 and AMOLED keep every large buffer in internal RAM.

## Internal SRAM: always resident (static)

Measured from the linked ELFs (C6 boards after the Wi-Fi-in-flash and heap-scratch-layout changes: IRAM -34 KB, `.bss` -14/-17 KB) (`xtensa-esp32-elf-size -A build*/lvgl_example.elf`, the
builds present in this checkout). Sizes in bytes.

| Section | LCD-1.47 | AMOLED 1.8 | ThingPulse (ESP32) |
|---|---|---|---|
| IRAM code (`.iram0.text`) | 82,894 | 82,282 | 110,159 (+1,027 vectors) |
| `.data` (initialised globals) | 16,085 | 15,877 | 18,504 |
| `.bss` (zeroed globals) in internal RAM | 120,536 | 139,752 | 90,400 |
| **Static internal total** | **~214 KB** | **~232 KB** | **~106 KB DRAM + ~110 KB IRAM** |
| Internal RAM the linker gives the app | 452,112 (441.5 KB) | 452,112 | n/a (split IRAM/DRAM) |
| **Left for the heap after boot** | **~227 KB** | **~209 KB** | ~250 KB (docs/development.md) |
| Static `.bss` in PSRAM (`.ext_ram.bss`) | n/a | n/a | 235,856 (230 KB of 4 MB) |

Of the `.bss`, the app's own statics are the big part: `ha_client.c` + `main.c` hold about 52 KB
(LCD-1.47) and 61 KB (AMOLED), mostly the per-page/per-row tables sized by `LAYOUT_MAX_PAGES` x
`LAYOUT_MAX_ROWS` (16 on the grid boards, 4 on the LCD-1.47). On the ThingPulse the same tables are
`BSP_BIG_BSS` = PSRAM. The rest of the `.bss` is ESP-IDF (Wi-Fi, lwIP, FreeRTOS, LVGL globals).

This is why the AMOLED cap is 4 pages: every extra page grows these tables in the scarce internal
RAM.

## Internal SRAM: allocated at runtime

These come from the heap, so they cut into the "left for the heap" row above. Numbers are
estimates derived from the configuration (not measured on a running device) unless marked
**measured**; check on a device with the `internal heap free N, largest M` log line when Wi-Fi
comes up (`main/ha_client.c`) and the free-heap diagnostic posted to HA.

### Resident after startup (until reboot)

| What | LCD-1.47 | AMOLED 1.8 | ThingPulse | Source |
|---|---|---|---|---|
| LVGL draw buffer(s) (`H_RES x DRAW_LINES x 2 B`) | 172x50 x2 buffers = 34.4 KB | 368x20 x1 buffer = 14.7 KB, plus the panel's own transfer buffer (`bsp_display.c`) | 320x40 x2 buffers = 51.2 KB | `bsp_board.h`, `main.c` |
| LVGL task stack | 10 KB | 10 KB | 10 KB | `main.c` (`task_stack`) |
| HA task stack | 8 KB | 12 KB | 12 KB | `BSP_HA_STACK` |
| Wi-Fi static RX buffers | 10 x ~1.6 KB = ~16 KB | 10 x ~1.6 KB = ~16 KB | 8 x ~1.6 KB (PSRAM if allocatable) | sdkconfig |
| Wi-Fi/lwIP/event/timer/idle task stacks and control blocks | ~15-25 KB | ~15-25 KB | ~15-25 KB | ESP-IDF defaults |
| LVGL objects for the current UI (custom `malloc`) | grows with pages x cards; the biggest variable | same, capped by 4 pages | PSRAM (malloc threshold 0) | `CONFIG_LV_MEM_CUSTOM=y` |
| Card data records (`s_rec`, heap blocks per row) | grows with the dashboard | same | PSRAM | `ha_client.c` |
| WebSocket client buffers (2 KB each way) | ~4 KB | ~4 KB | ~4 KB | `ha_client.c`, `dash_fetch.c` |
| **Measured: heap free after Wi-Fi is up** | not recorded | not recorded | **~69 KB free, ~40 KB largest block** | `docs/development.md` |

### Loaded sometimes (transient)

| What | Size (estimate) | When |
|---|---|---|
| TLS session to HA (mbedTLS in 16 KB + out 4 KB content buffers, handshake contexts) | ~35-45 KB peak per connection; dynamic-buffer mode frees the in/out buffers and config data when idle | every (re)connect to HA, which happens often |
| CA bundle parse | up to ~10 KB while verifying | TLS handshake, then freed (`MBEDTLS_DYNAMIC_FREE_CA_CERT`) |
| Second TLS connection (dashboard fetch socket while the live socket is open, or OTA download) | another ~35-45 KB | dashboard refresh every minute; OTA check/download |
| OTA task stack + HTTP buffers (8 KB + 4 KB rx + 2 KB tx) | ~14 KB plus the TLS above | update check/install |
| Wi-Fi dynamic TX/RX buffers (up to 32 / 32 on C6, 16 on ThingPulse, ~1.6 KB each) | up to ~50 KB burst, usually a few KB | bursts of traffic; the main cause of heap fragmentation |
| lwIP TCP send/receive windows (5,760 B each per socket) | ~11 KB per busy socket | open connections |
| LVGL layer buffer (`LV_LAYER_SIMPLE_BUF_SIZE` 24 KB) and rotation buffer (`LV_DISP_ROT_MAX_BUF` 10 KB) | up to 24 KB / 10 KB | drawing with opacity/transforms, rotated screen |
| Large JSON/message buffers (dashboard payload, picture decode) | up to the message size, one contiguous block | dashboard fetch, image cards; fails with "message too large" when the largest free block is too small |
| Setup portal: DNS task 3 KB, HTTP server task 6 KB, socket buffers | ~15 KB | only while the setup portal runs |
| Screenshot task (3 KB stack + 2 KB buffer) | ~5 KB | only when `tools/screenshot.py` asks |

## What this means

- **LCD-1.47 and AMOLED**: ~209-227 KB heap after boot, of which draw buffers, stacks and Wi-Fi
  take the resident part and TLS peaks the rest. The tightest moments are an HA reconnect or an
  OTA while the dashboard is loaded; fragmentation (largest free block) matters more than the
  total.
- **ThingPulse**: PSRAM absorbs the big tables, LVGL objects and TLS buffers
  (`SPIRAM_MALLOC_ALWAYSINTERNAL=0`, `MBEDTLS_EXTERNAL_MEM_ALLOC`), but internal RAM is still
  short for task stacks and DMA, so Wi-Fi code runs from flash and RX buffers are reduced
  (`docs/development.md`, "ThingPulse memory").

## Reproduce

```bash
size=~/.platformio/packages/toolchain-xtensa-esp32/bin/xtensa-esp32-elf-size   # reads the RISC-V ELFs too
$size -A build/lvgl_example.elf            # LCD-1.47
$size -A build-amoled/lvgl_example.elf     # AMOLED 1.8
$size -A build-thingpulse/lvgl_example.elf # ThingPulse
```

`idf.py size-components` (via `tools/idf-*.sh`) gives the per-library split. Static figures change
with every build; refresh this file when a board's `.bss` moves by more than a few KB.
