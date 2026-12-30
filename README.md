# HA ESP Screens

Touch screens for Home Assistant, built on ESPHome and LVGL, that you set up with a JSON file.

One firmware runs on every screen. Each screen downloads its own layout from Home Assistant:
which pages it shows, in which order, and which entities they control. To change a screen you
edit its JSON file. **No recompile and no reflash.**

![Screens](docs/screenshots-overview.png)

## Features

- **12 page types**: Home, climate (AC), lights grid, RGB bed light, family calendar, weather
  forecast, weather station, energy (solar, battery, grid), camera, security, safety (smoke and
  water leak), plus an automatic screensaver.
- **Repeat pages**: two AC pages, two light grids or two bed lights on the same screen.
- **Navigation**: swipe left and right between pages, **swipe up** for a grid of all pages
  (app-style icons whose icon, colour and name you can set in the JSON; tap one to jump there),
  and **swipe down** from any page to go Home. Only a long, deliberate drag (70% of the screen
  by default) counts, and a tab on the screen edge shows how far you are.
- **Reliable touch**: the firmware cleans up the touch panel's readings itself, so a glitchy
  reading or a missed finger-lift never turns into a wrong tap or a page change. Taps show the
  new state straight away, with three pulsing dots on the control until Home Assistant confirms.
- **About 700 Material Design icons** ("Home Automation" set), by name (`"mdi:ceiling-fan"`), or
  the icon the entity already has in Home Assistant.
- **Soft page fades**: the backlight dips for a moment while the page changes, and a little slower when
  the screensaver starts or wakes. Set `page_animation` to `"none"` for instant changes.
- **Sliding clock digits**: when the time changes, the digits that differ slide up and fade into the
  new ones, on every clock (screensaver, Home and page headers)
- **Screensaver** with a big clock, date, weather, the room's own temperature and humidity, and a
  greeting ("Good morning, Alex").
  It has its own day and night brightness, and a different night brightness while chosen
  lights are on.
- **Status icons** on Home and the screensaver: alarm state (green or red shield), where the power
  comes from (sun, battery or grid), a red door while any door or window is open, and a red smoke
  detector or water drop during a smoke or leak alarm.
- **Security page**: alarm state with an Arm/Disarm button and the list of open doors and windows.
- **Safety page and alarm screen**: smoke and water leak sensors. An alarm puts a red full-screen
  alert over any page, with what and where; an X dismisses it.
- **Rain radar**: a button on the Weather page opens a panel with the latest rain radar from
  RainViewer over a dark map of your area (one still picture, refreshed every few minutes). If a
  download fails, the time of the last picture turns amber with "not updated" and the screen
  tries again a minute later.
- **Camera page**: up to 2 cameras and 2 buttons (privacy, siren, scenes...). The feed starts
  only when you tap PLAY and downloads in the background, so the screen never freezes.
- The layout is **cached in flash**, so a screen boots into its last layout even when Home Assistant
  is down.

## Hardware

Made for the **Guition JC3248W535** (ESP32-S3, 16 MB flash, 8 MB PSRAM, 3.5" 320x480 AXS15231B
QSPI display with capacitive touch), used in landscape (480x320).

What I used:

- **Screen**: "ESP32-S3 3.5-inch Capacitive Touch Screen Module IPS 320x480" (Guition JC3248W535)
  from [AliExpress](https://th.aliexpress.com/item/1005013400967470.html).
- **Enclosure**: 3D-printed
  [Guition JC3248W535 3.5" Desk Case with Optional LED](https://makerworld.com/en/models/3463113-guition-jc3248w535-3-5-desk-case-with-optional-led)
  from MakerWorld.

Tested with ESPHome 2026.11 and LVGL 9.6 (esp-idf framework).

## How it works

```
Home Assistant                                    Screen (ESP32-S3)
/config/www/bedside/bedside-1.json  ── HTTP ──▶  downloads the layout, caches it in flash,
                                                  builds the pages (bedside.h)
entity states                       ── API ───▶  live updates on the pages
                                    ◀── API ───  taps call Home Assistant actions
```

| File | Copy to (in Home Assistant) | What it is |
|---|---|---|
| [`esphome/bedside-1.yaml`](esphome/bedside-1.yaml) | `/config/esphome/bedside-1.yaml` | One per screen: name, API key, Home Assistant address. |
| [`esphome/bedside/bedside-common.yaml`](esphome/bedside/bedside-common.yaml) | `/config/esphome/bedside/` | Shared firmware: display, touch, fonts, Home Assistant calls. |
| [`esphome/bedside/bedside.h`](esphome/bedside/bedside.h) | `/config/esphome/bedside/` | The UI engine: draws every page. |
| [`esphome/bedside/camfeed.h`](esphome/bedside/camfeed.h) | `/config/esphome/bedside/` | Camera feed: downloads and decodes snapshots in the background. |
| [`esphome/bedside/radarfeed.h`](esphome/bedside/radarfeed.h) | `/config/esphome/bedside/` | Rain radar: downloads the latest radar in the background and lays it over the base map. |
| [`tools/radar_map.py`](tools/radar_map.py) | run it on a PC | Makes the radar's base map PNG for your location; copy it to `/config/www/bedside/radar-map.png`. |
| [`config/example.json`](config/example.json) | `/config/www/bedside/bedside-1.json` | The layout of that screen. |

## Install

1. **Copy the files** as in the table above, for example with the File editor, Studio Code
   Server or Samba add-on. If `/config/www` did not exist before, restart Home Assistant once so
   that `/local/` is served.
2. **Edit `bedside-1.yaml`**: set `api_key` (the ESPHome dashboard creates one when you add a
   device, or run `openssl rand -base64 32`) and `ha_url`, your Home Assistant address on the local network.
   Wi-Fi comes from the ESPHome dashboard's secrets (`wifi_ssid`, `wifi_password`). Also add
   `ap_password` there (at least 8 characters): it protects the fallback hotspot the screen
   starts when it loses Wi-Fi.
3. **Edit the JSON** with your own entities. See the [configuration reference](docs/CONFIG.md).
   **Don't put anything private in it.** Files in `/config/www` are served without a login,
   so if your Home Assistant is reachable from the internet, anyone with the address can read
   the layout, including your entity names, door sensors and cameras.
4. **Install** from the ESPHome dashboard. Use USB the first time, then install over the air.
   The first build takes a while.
5. In **Settings > Devices & services > ESPHome > your screen > Configure**, turn on
   **Allow the device to perform Home Assistant actions**. Without it, taps do nothing and the
   calendar and forecast stay empty.

The screen downloads its JSON when it connects, restarts once to apply it, and from then on
boots straight into that layout.

### More screens

Copy `bedside-1.yaml` to `bedside-2.yaml` and change `name`, `friendly_name` and `api_key`.
Then put its layout in `/config/www/bedside/bedside-2.json`. All screens share the files in
`bedside/`.

### Changing a layout

1. Edit `/config/www/bedside/<screen name>.json`.
2. Press **Reload screen config** on the device in Home Assistant, or wait up to 30 minutes.
   The screen restarts by itself if the file changed.

## Configuration

The full reference of every JSON key and page type is in [docs/CONFIG.md](docs/CONFIG.md).
A short example:

```json
{
  "weather": "weather.forecast_home",
  "calendar": "calendar.family",
  "greeting_name": "Alex",
  "screensaver_after": 60,
  "pages": [
    {
      "type": "home",
      "tiles": [
        { "entity": "light.bedroom_main", "name": "Main lights", "icon": "light-recessed" },
        { "entity": "fan.bedroom_fan", "name": "Fan" }
      ]
    },
    { "type": "climate", "entity": "climate.bedroom_ac", "name": "Bedroom AC" },
    { "type": "weather" }
  ]
}
```

## Designs

These mockups were drawn before the build. Each page in the firmware follows its mockup.

![Design mockups](docs/design-overview.png)

The screenshots at the top come from a desktop LVGL simulator running the real `bedside.h`
with [`config/example.json`](config/example.json): every page, the rain radar panel, the smoke
alarm screen, the screen list and the swipe-up tab, and the screensaver. They are in
[`docs/screenshots/`](docs/screenshots/), and each mockup is in [`docs/design/`](docs/design/).

## Notes

- ESPHome only compiles the LVGL widgets and fonts that the YAML uses. Pages are built in
  C++, so `bedside-common.yaml` holds a hidden page with one of each widget type that
  `bedside.h` uses. Keep it if you change things.
- The page order in `bedside-common.yaml` must match the `Page` enum in `bedside.h`.
- The JSON must stay under about 7.9 KB, because that is what the flash cache holds.
- Touches are handled by the firmware itself, not by LVGL's gesture detector: it drops one-off
  wild readings from the touch panel, treats a missed finger-lift as a new tap instead of a
  drag, and never lets a page swipe count as a tap. `touch_timeout: 80ms` on the touchscreen
  is part of this: the panel does not always report the lift on its own.

## License

[MIT](LICENSE). The Material Design Icons, Montserrat and Rubik (Hebrew letters) fonts are downloaded at build
time and keep their own licenses (Apache 2.0 and SIL Open Font License).
