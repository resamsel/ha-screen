# Architecture

ha-screen is ESP-IDF firmware (C, LVGL 8, FreeRTOS) that turns a small touch display into a
Home Assistant dashboard. The pages are not configured on the board: they are read from an HA
dashboard view. The board keeps its own settings, and HA sees and changes them as the entities of
an ESPHome device (`esphome_api.c`, the ESPHome native API on port 6053).

## Overview

```mermaid
flowchart TB
    subgraph HA["Home Assistant"]
        REST["REST API<br/>/api/states, /api/services,<br/>/api/history, /api/template,<br/>camera_proxy / image_proxy"]
        WS["WebSocket API<br/>lovelace/config, subscribe_entities,<br/>recorder/statistics, frontend/get_icons,<br/>get_themes"]
        ESPH["ESPHome integration<br/>the board as a device:<br/>switch / number / select / text / update"]
    end
    GH["GitHub Releases<br/>ha-screen*.bin, mdi_icons.bin"]
    PHONE["Phone / laptop<br/>(setup portal)"]

    subgraph FW["Firmware (main/)"]
        direction TB
        APP["main.c<br/>app_main, LVGL UI: pages, cards,<br/>config panel, gestures, night mode,<br/>screensaver, notifications"]

        subgraph HATASK["HA task (ha_client.c)"]
            CLIENT["ha_client<br/>polling, live websocket,<br/>service calls"]
            DASH["dash_fetch<br/>websocket sessions"]
        end

        subgraph PURE["Pure logic (host-tested, test/)"]
            LAYOUT["layout<br/>dashboard JSON → ha_layout_t"]
            GRID["grid / grid_page<br/>HA 12-column card grid"]
            LIVE["live<br/>subscribe_entities diffs"]
            MISC["cal_parse · curve · names ·<br/>notify · theme · screen ·<br/>icon_rule · imu · tz"]
        end

        EAPI["esphome_api<br/>native API server :6053,<br/>settings as entities"]
        PROV["provision<br/>NVS settings, AP + web form,<br/>captive DNS task"]
        OTA["ota<br/>check task, update mode,<br/>rollback confirm"]
        STORE["cache_store / layout_store<br/>last layout + card data"]
        ICONS["icons<br/>MDI blob lookup"]
        SHOT["screenshot<br/>serial commands task"]
        ASSETS["fonts/, bg_dark/light,<br/>ha_logo (generated)"]
    end

    subgraph BSP["Board support (components/esp_bsp/, chosen at build time)"]
        WS147["waveshare_c6_147<br/>ESP32-C6, 172×320 LCD<br/>JD9853 + AXS5106 touch,<br/>QMI8658 IMU"]
        TP["thingpulse_epulse_35<br/>ESP32, 320×480<br/>ILI9488 + FT5x06 touch"]
        AM18["waveshare_c6_amoled_18<br/>ESP32-C6, 368×448 AMOLED<br/>CO5300/SH8601 + CST820/FT3168 touch,<br/>TCA9554 resets, QMI8658 IMU"]
        COMMON["common<br/>QMI8658 driver (both C6 boards)"]
    end

    subgraph FLASH["Flash partitions"]
        NVS[("nvs<br/>Wi-Fi, HA URL/token,<br/>local settings")]
        SLOTS[("ota_0 / ota_1<br/>app slots")]
        ICONP[("icons<br/>mdi_icons.bin")]
        CACHEP[("cache<br/>layout + data")]
    end

    LVGL["LVGL 8 + esp_lvgl_port"]

    CLIENT <-->|HTTP| REST
    CLIENT <-->|live events,<br/>service calls| WS
    DASH <--> WS
    EAPI <-->|settings, states,<br/>update| ESPH
    EAPI <-->|settings| APP
    OTA -->|HTTPS download| GH
    PHONE -->|http://192.168.4.1| PROV

    CLIENT -->|callbacks<br/>layout, states, graphs, …| APP
    APP -->|taps: toggle, set value,<br/>page / settings changes| CLIENT
    CLIENT --> LAYOUT & LIVE & MISC
    APP --> GRID & MISC
    CLIENT --> STORE
    APP --> ICONS & ASSETS
    APP --> LVGL
    SHOT --> APP

    PROV --> NVS
    STORE --> CACHEP
    ICONS --> ICONP
    OTA --> SLOTS & ICONP

    LVGL --> BSP
    APP -->|init, backlight, IMU| BSP
```

## Runtime flow

```mermaid
sequenceDiagram
    participant Boot as app_main
    participant UI as UI (LVGL task)
    participant HAT as HA task
    participant HA as Home Assistant

    Boot->>Boot: nvs, icons_init, BSP (I²C, SPI, display, touch), LVGL
    Boot->>Boot: ota_run_pending() — update mode only: download app + icons, reboot
    alt settings missing / BOOT held / HA unreachable
        Boot->>Boot: provision: open AP "screen_xxxxxx" + web form
    end
    Boot->>UI: build screen from cached layout + data (cache partition)
    Boot->>HAT: ha_client_start(callbacks)
    HAT->>HA: lovelace/config (dashboard view), theme, icons
    HAT->>UI: layout_cb → rebuild pages
    HAT->>HA: subscribe_entities (websocket)
    loop live
        HA-->>HAT: state diffs
        HAT->>UI: state / graph / picture callbacks (under LVGL lock)
    end
    loop every minute
        HAT->>HA: re-read dashboard; rebuild only when it changed
    end
    UI->>HAT: tap → call_service (toggle, set_value, …)
    HAT->>HA: call_service over the live websocket (REST fallback)
```

## Pieces

| Area | Where | Notes |
|---|---|---|
| Entry point and UI | `main/main.c` | All LVGL widgets; runs page rendering, the config panel, gestures, night mode and the screensaver. Touches LVGL only with `lvgl_port_lock` held. |
| HA client | `main/ha_client.c`, `main/dash_fetch.c` | One FreeRTOS task (`"ha"`). Owns all network I/O to HA: REST requests, short websocket sessions, the live `subscribe_entities` socket. Reports to the UI through `ha_client_set_*_cb` callbacks. |
| Layout | `main/layout.c` | Parses a `lovelace/config` view into `ha_layout_t` (pages → cards → items). The `LAYOUT_GRID` build (ThingPulse, AMOLED 1.8: `HA_SCREEN_GRID`) keeps HA's grid sizes; `HA_SCREEN_MAX_PAGES` caps the pages (4 on the AMOLED, no PSRAM). |
| Grid | `main/grid.c`, `main/grid_page.c` | HA's sections-view grid (12 columns) → pixel blocks per card. |
| Pure helpers | `cal_parse`, `curve`, `live`, `names`, `notify`, `screen`, `theme`, `icon_rule`, `imu`, `tz` | No I/O, no LVGL; built and run on the host by `test/run.sh`. |
| Persistence | `provision.c` (NVS), `cache_store.c` / `layout_store.c` (`cache` partition) | Settings in NVS; last good layout and card data in flash so the board starts without HA. |
| OTA | `main/ota.c` | Checks GitHub `releases/latest`; downloads in a dedicated *update mode* boot (more free heap for TLS), then rolls back unless confirmed after 60 s. |
| Icons | `main/icons.c`, `tools/make_icons.py` | Material Design Icons in their own `icons` partition, mapped at boot. |
| Board support | `components/esp_bsp/<board>/` | Same `bsp_*` API per board; `components/esp_bsp/CMakeLists.txt` picks the directory from the target / `HA_SCREEN_BOARD`, plus `common/` (the QMI8658 IMU driver). A board's `bsp_board.h` can also set UI hints: `BSP_UI_SCALE` (config text size), `BSP_CORNER_R` / `BSP_CORNER_PAD` (rounded screen corners), `BSP_EVEN_AREAS` (panels that need even flush areas). |
| Panel drivers | `components/esp_lcd_jd9853/`, `components/esp_lcd_touch_axs5106/` | Local drivers for the LCD-1.47; the other boards use managed components (`main/idf_component.yml`). |
| Legacy | `components/lvgl_ui/` | Waveshare demo tiles; not used by the firmware. |
| Tooling | `tools/` | Board build wrappers (`idf-thingpulse.sh`, `idf-amoled.sh`), asset generators, `screenshot.py`, `package_release.sh`. |
| Tests | `test/*.c`, `test/e2e/` | Host unit tests for the pure modules; pytest end-to-end tests drive a real board over serial. |

## Boards

One source tree, one firmware image per board. The board is a build-time choice:

| Board | Target | BSP dir | sdkconfig / partitions |
|---|---|---|---|
| Waveshare ESP32-C6-Touch-LCD-1.47 | `esp32c6` | `waveshare_c6_147` | `sdkconfig.defaults`, `partitions.csv` |
| ThingPulse ePulse Feather + 3.5" wing | `esp32` | `thingpulse_epulse_35` | `sdkconfig.defaults.esp32`, `partitions.thingpulse.csv` |
| Waveshare ESP32-C6-Touch-AMOLED-1.8 | `esp32c6` | `waveshare_c6_amoled_18` | `sdkconfig.defaults` + `sdkconfig.defaults.amoled`, `partitions.amoled.csv` |

Build commands and flashing are in [docs/development.md](docs/development.md).
