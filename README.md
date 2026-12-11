# ha-screen

Home Assistant display for three boards:

- **Waveshare ESP32-C6-Touch-LCD-1.47** (172x320): a page shows its cards stacked in portrait,
  side by side in landscape.
- **ThingPulse ePulse Feather + 3.5" display/capacitive touch FeatherWing** (ESP32, 320x480): a
  page follows HA's own card grid (see *ThingPulse and AMOLED 1.8: HA's card grid* below).
- **Waveshare ESP32-C6-Touch-AMOLED-1.8** (368x448 AMOLED): HA's card grid like the ThingPulse,
  up to 4 pages (no PSRAM for more).

Each board has its own firmware and release file (`ha-screen.bin`, `ha-screen-thingpulse.bin`,
`ha-screen-amoled.bin`);
building and flashing are in `docs/development.md` ("Boards").
Settings (HA URL, settings entities, poll interval, graph style) are in `main/config.h`.

## Pages from a dashboard

The main-screen pages come from an HA dashboard view chosen on the board (config panel; asked for
once the board first reaches HA). The board re-reads it every minute and rebuilds when it changed:

- each section = one page; its heading card = the page title
- `tile` cards = value rows (up to 4), in dashboard order; name = the card's name or the
  entity's friendly name
- a `sensor` card with `graph: line` = a graph page (span = `hours_to_show`, default 24)
- an `entity` card = like a tile
- a `gauge` card = the value on a half-circle arc (`min`/`max`, `severity` colours like HA)
- a `glance` card = one cell per entity (icon, state, name), up to 4 per page
- an `entities` card = one row per entity (icon, name, state), up to 4 per page; its title becomes the section heading; dividers and other special rows are skipped
- a `thermostat` card = the target temperature between − and + (sent 1 s after the last tap, within the entity's min/max and step), the action (heating, idle, ...) and the current temperature below
- a `media-control` card = name, title and artist (the state when nothing plays), play/pause and next buttons
- a `light` card = name and brightness, an on/off button and a brightness bar: a tap on the bar sets the brightness there (sent 0.6 s after the last tap)
- an `alarm-panel` card = name and state, the arm buttons of its `states` (home and away by default) while disarmed, else a Disarm button; a numeric code is typed on a keypad (sent once, never stored; text codes aren't supported; OK with no digits sends none, for a default code)
- a `button` card = a tap toggles on/off entities, runs scripts, activates scenes and presses
  `button.*` / `input_button.*` entities
- a `picture-entity` card = a picture fitted into its block, name along the bottom
  (`show_name: false` hides it). Source: `camera_image`, else `image` (URL, absolute or relative
  to HA; the HA token is only sent to HA), else the card's own `camera.*`/`image.*` entity.
  Cameras refresh every 60 s while the page is shown (`HA_PICTURE_INTERVAL_MS`), image entities
  when their state changes, URLs on each page visit. JPEG (baseline) and PNG (non-interlaced)
- a `weather-forecast` card = current weather of a `weather.*` entity: icon, condition, name,
  temperature and humidity; with `show_forecast: true` also a forecast row (daily, or hourly
  with `forecast_type: hourly`) when the block is tall enough, as many columns as fit
- a `calendar` card = the events of its `calendar.*` entities, merged, in the card's
  `initial_view`: Day = today's events ("● 13:00 title … 1h": a dot in the calendar's colour, the duration right-aligned, long
  titles on up to two lines), List (7 days) = the next 7 days'
  events under day headings, Month (HA's default) = a month grid with today circled and a dot on
  days with events. Up to 8 events, as many as fit. The heading is `title`, else the date.
  Up to 4 calendar cards per dashboard view
- icons on tiles, sensor graphs and buttons, as in HA: the card's `icon`, else the entity's,
  else HA's icon for its integration, device class or domain (`show_icon: false` hides it).
  All Material Design Icons are built in (`tools/make_icons.py` -> `main/mdi_icons.bin`)
- up to 12 pages (AMOLED 1.8: 4); anything else (other cards, missing or non-numeric entities) is skipped

### ThingPulse and AMOLED 1.8: HA's card grid

On the ThingPulse and the AMOLED 1.8 a section's cards take the place HA's sections view gives them: 12 columns
across the screen and 6 rows in portrait (4 in landscape), stretched to fill the screen, with 8 px gaps. A card's
size is its `grid_options` (or older `layout_options`), else HA's default for its type; `rows:
auto` cards (entities, glance, ...) get the height their entities need. Cards flow left to
right and wrap like in HA. A first heading is the page title; later headings are a full-width
label row. A card the board can't draw keeps its place empty. The page ends after the last row
that fits completely: cards below it are left out. Hidden cards (visibility, conditional)
take no space, so the cards below move up. Text grows up to 2x when a card has room for it
(full width, 2+ rows).

The last good layout is kept in flash, so the board starts with it when HA isn't reachable.

### Board name and settings in HA

The board shows up in HA as an ESPHome device (*Settings → Devices & services*, "ESPHome device
found"); its settings are that device's entities. Each board gets an ID from its MAC, e.g.
`screen_a1b2c3`; its name (e.g. `kitchen`) is set in the setup portal and names the device, so
its entities are `<domain>.kitchen_*`:

| Entity (name `kitchen`)               | Value                                              |
|---------------------------------------|----------------------------------------------------|
| `switch.kitchen_dark_theme`           | on = dark theme, off = light (not on e-paper)      |
| `switch.kitchen_landscape`            | on = landscape, off = portrait                     |
| `switch.kitchen_presentation`         | presentation mode on/off                           |
| `number.kitchen_presentation_interval`| seconds per page                                   |
| `switch.kitchen_night`                | night mode: backlight at the night brightness      |
| `number.kitchen_night_brightness`     | backlight % at night, 0 = off                      |
| `number.kitchen_screen_timeout`       | screen off after N s without touch, 0 = never      |
| `number.kitchen_brightness`           | backlight %                                        |
| `switch.kitchen_screensaver`          | clock screensaver                                  |
| `select.kitchen_dashboard`            | the dashboard                                      |
| `select.kitchen_view`                 | the view                                           |
| `number.kitchen_page`                 | page, from 1                                       |
| `text.kitchen_notification`           | a message to show (see Notifications)              |
| `switch.kitchen_auto_rotate`          | turn the screen with the board (see Auto-rotate)   |
| `update.kitchen_firmware_update`      | install the latest release (see Firmware updates)  |

The board keeps every setting itself, so it works the same while HA is away. Changes on the
board show in HA right away, and changes in HA reach the board right away. Backlight entities
are left out on e-paper, auto-rotate on boards without an IMU.

Boards before v0.8.0 used helpers (`input_boolean.<name>_theme`, `input_text.<name>_view`,
...) instead. The board no longer reads or writes them: delete them under *Settings → Devices &
services → Helpers*, and point automations at the entities above.

### Auto-rotate

Config panel > Display > Auto-rotate turns the screen with the board (all 4 directions,
upside-down too), read from the built-in IMU. Lying flat keeps the current rotation; a new one
is taken once the board was held that way for 0.5 s. While it's on, the board writes portrait /
landscape to `switch.<name>_landscape` and ignores changes to it from HA; picking
Portrait or Landscape turns auto-rotate off. HA turns it on and off with
`switch.<name>_auto_rotate`.

### Touch feedback

A tap shows a short, translucent ripple and a swipe a fading line, so you see the board got your
touch. Config panel > Display > Show touches turns it off (on by default).

### Notifications

Setting `text.<name>_notification` shows its text as a banner at the top of the screen
(up to 3 lines; longer text ends in "..."). It wakes the screen and goes away after 30 s or
on a tap; then the board empties the entity, so the same message can be sent again. A new
message replaces the one shown. Up to 255 characters: Latin letters, common punctuation
(– “ ” … € →) and about 270 common emoji (🧺 ⚠️ 🚪 🔥 ✅ ...), in the text colour; other emoji
show as a box (the list is `EMOJI` in `tools/make_fonts.py`). Line breaks: a real one from an automation, or `\n` typed into the entity
(`\\` for a backslash). Example automation action:

```yaml
action: text.set_value
target:
  entity_id: text.kitchen_notification
data:
  value: "Washing machine done\nPlease empty it"
```

### Firmware updates

The config panel's *Firmware* page shows the running version and, after a check when the page
opens (at most every 10 minutes), the latest release's; the list says *Update available* when
they differ. *Update* installs the
latest [release](https://github.com/resamsel/ha-screen/releases) (firmware and icons) over
Wi-Fi and restarts; if
the new firmware doesn't run for a minute, the board goes back to the previous one. Boards
flashed before OTA support need one USB flash of everything first (see `docs/development.md`).

HA can start an update too: `update.<name>_firmware_update` shows the running and the latest
version, and *Install* on its card (or the `update.install` action) installs the latest release
the same way.

### Night mode

While `switch.<name>_night` is on, the backlight runs at the night brightness (0 = off);
a touch on a dark screen only wakes it. The board has no schedule of its own: switch it
from HA. Example automation (*Settings → Automations → Create → Edit in YAML*), night from
sunset to dawn (30 min before sunrise) for a board named `kitchen`:

```yaml
alias: "kitchen screen: night mode at sunset, off at dawn"
mode: single
triggers:
  - trigger: sun
    event: sunset
    id: night
  - trigger: sun
    event: sunrise
    offset: "-00:30:00"
    id: day
actions:
  - choose:
      - conditions:
          - condition: trigger
            id: night
        sequence:
          - action: switch.turn_on
            target:
              entity_id: switch.kitchen_night
    default:
      - action: switch.turn_off
        target:
          entity_id: switch.kitchen_night
```

Any other trigger works the same way: a time, a bedtime scene, presence, a `schedule` helper.

### Views by time of day

`select.<name>_view` switches the board's view, so an automation can show a morning view
(clock, today's weather) in the morning and the usual one later. This one also cycles through
the morning view's pages (presentation mode) and stops at 9:

```yaml
alias: "kitchen screen: morning view 6-9, main view after"
mode: single
triggers:
  - trigger: time
    at: "06:00:00"
    id: Morning        # the view's title
  - trigger: time
    at: "09:00:00"
    id: Home
actions:
  - action: select.select_option
    target:
      entity_id: select.kitchen_view
    data:
      option: "{{ trigger.id }}"
  - action: >-
      {{ 'switch.turn_on' if trigger.id == 'Morning' else 'switch.turn_off' }}
    target:
      entity_id: switch.kitchen_presentation
```

The trigger IDs are the views' titles, as the select lists them.

### Offline alert

The board posts its diagnostics (`sensor.<name>_uptime`, ...) every 5 min. These sensors don't
turn `unavailable` when the board goes away; they just stop changing. This alerts after 15 min
without an update and clears the notification when the board is back:

```yaml
alias: "kitchen screen: offline alert"
mode: single
triggers:
  - trigger: template
    value_template: >-
      {% set s = states.sensor.kitchen_uptime %}
      {{ s is not none and now() - s.last_updated > timedelta(minutes=15) }}
actions:
  - action: persistent_notification.create
    data:
      notification_id: kitchen_screen_offline
      title: kitchen screen is offline
      message: >-
        No update since {{ as_local(states.sensor.kitchen_uptime.last_updated).strftime('%H:%M') }}.
        Check its power and Wi-Fi.
  - wait_for_trigger:
      - trigger: state
        entity_id: sensor.kitchen_uptime
  - action: persistent_notification.dismiss
    data:
      notification_id: kitchen_screen_offline
```

For a push to your phone, add a `notify.mobile_app_<phone>` action next to the notification.

## Wi-Fi and Home Assistant setup

Wi-Fi name and password, the HA URL and the HA token are kept in flash (NVS) and set on the
board itself, so CI firmware can be flashed as-is. The board opens a **setup portal** when:

- a setting is missing (first boot),
- the BOOT button is held while it powers on (ThingPulse: press and hold BOOT about 1 s after
  pressing RST; held at power-on, the ESP32 starts its flash downloader instead), or
- Wi-Fi or Home Assistant didn't work within 2 min of booting (`HA_WIFI_PORTAL_S`): no Wi-Fi,
  HA unreachable at the URL, or the token rejected. The form then says which.

The screen then shows an access point named after the board ID (`screen_a1b2c3`): join it with a phone (the setup page
usually opens by itself, else open `http://192.168.4.1`), fill in the form and save; the board
restarts and connects. The form also asks for the device name (default: the board ID). Empty
password or token fields keep the stored value. With settings
already stored, the portal gives up after 5 min without a connected phone
(`HA_PORTAL_IDLE_S`) and restarts normally, so a router outage doesn't strand the board.

### Optional build-time defaults

`WIFI_SSID`, `WIFI_PASS` and `HA_TOKEN` environment variables, if set at build time, are used
until the portal stores a value (`HA_URL_DEFAULT` in `main/config.h` likewise). Keep them in
`.env` (gitignored; copy `.env.example`), which the build command passes to Docker with
`--env-file`. Format: `NAME=value`, one per line, no quotes. They end up in the generated
`build/esp-idf/main/secrets_env.h` and anyone with such a binary can read them; leave them
unset for firmware you share.

| Variable    | Value                                                        |
|-------------|--------------------------------------------------------------|
| `WIFI_SSID` | Wi-Fi network name                                           |
| `WIFI_PASS` | Wi-Fi password                                               |
| `HA_TOKEN`  | HA > your profile > Security > Long-lived access tokens      |

## Start-up cache

The last dashboard layout and card data (values, graph history, buttons, weather, calendars, icons, theme)
are kept in the `cache` flash partition and shown right after booting, before Wi-Fi and HA
answer. The layout is saved when it changes, the data a minute after start and then at most
every 15 min (`HA_CACHE_INTERVAL_MS`). The partition table must be flashed once (see below).

## Screenshots

With the board on USB, `python3 tools/screenshot.py [port] [out.png]` saves what is on screen
(needs pyserial and Pillow; the board redraws once and streams it over the cable).
`--page=` sends any command first: a digit shows that page, `V<n>` shows dashboard view n,
`C<n>` opens config panel page n (`C9` closes it).

All screens, dark and light, portrait and landscape: [docs/screenshots.md](docs/screenshots.md).

## Build and flash

```bash
docker run --rm -v "$PWD":/project -v ha-screen-build:/build -w /project \
  --env-file .env \
  espressif/idf:v5.3.2 sh -c 'idf.py -B /build build && cp /build/lvgl_example.bin /build/partition_table/partition-table.bin out/'
esptool --chip esp32c6 -p /dev/cu.usbmodem1101 -b 460800 write-flash 0x8000 out/partition-table.bin 0x10000 out/lvgl_example.bin
```

## Tests

Unit tests (host, run in CI):

```bash
docker run --rm -v "$PWD":/project -w /project espressif/idf:v5.3.2 sh test/run.sh
```

End-to-end tests against the flashed board over USB (local only; they only read, no setting
is changed): page switching, the config panel and its pages, the dashboard list, no crash in
the log.

```bash
pip install -r test/e2e/requirements.txt
pytest test/e2e -p no:cacheprovider --port /dev/cu.usbmodem14401
```
