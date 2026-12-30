# JSON configuration reference

Top level:

| Key | Meaning | Default |
|---|---|---|
| `weather` | Weather entity, used by Home, Weather and the screensaver | none |
| `calendar` | Calendar entity, used by Home and the Calendar page | none |
| `rotation` | 90 or 270, flips the screen | 90 |
| `brightness` | Backlight %, normal use | 100 |
| `screensaver_after` | Seconds without a touch before the screensaver (0 = never) | 300 |
| `page_animation` | `"fade"`: a quick dip of the backlight between pages, slower when the screensaver starts or wakes. `"none"`: pages change instantly. `"slide"`: short slide (choppy on this screen) | fade |
| `swipe_distance` | How far a finger must drag to change the page, in % of the screen width (sideways) or height (up/down for the screen list and Home), 20 to 95 | 70 |
| `greeting_name` | Name in the screensaver greeting: "Good morning" 5:00-9:59, "Good evening" 17:00-19:59, "Good night" 20:00-1:59, "Hi" at other times. Leave out for no greeting | none |
| `screensaver_brightness` | Backlight % during the screensaver in daytime (sunrise to sunset) | 30 |
| `night_screensaver_brightness` | Backlight % during the screensaver between sunset and sunrise (from Home Assistant's `sun.sun`) while all `night_lights` are off | same as `screensaver_brightness` |
| `night_lights` | List of light (or switch) entities for this room, e.g. `["light.a", "light.b"]`. At night, while any of them is on, the screensaver uses `night_lights_on_brightness` instead | none |
| `night_lights_on_brightness` | Backlight % at night while any of `night_lights` is on | same as `screensaver_brightness` |
| `security` | Alarm and door/window sensors, see below. Used by the Security page and the status icons | none |
| `room_temperature` | Temperature sensor of this room, shown with the humidity next to the weather on the screensaver | none |
| `room_humidity` | Humidity sensor of this room, shown next to the room temperature on the screensaver | none |
| `safety` | Smoke and water leak sensors, see below. Used by the Safety page, the red alarm screen and a status icon | none |
| `pages` | List of pages, in swipe order | |

`security` block:

```json
"security": {
  "entity": "input_select.security_system",
  "home_option": "Home",
  "arm_option": "Armed Home",
  "sensors": [
    { "entity": "binary_sensor.contact_sensor_5_door", "name": "Balcony door" },
    "binary_sensor.contact_sensor_door"
  ]
}
```

- `home_option` is the "alarm off" option; any other option counts as armed (red shield).
- The Security page button switches between `home_option` and `arm_option`
  (`input_select.select_option`, or `select.select_option` for a `select.` entity).
- `sensors`: up to 16 door/window sensors. "on" or "open" counts as open. A sensor without a
  `name` uses its Home Assistant name. Sensors with no signal are not listed.

`safety` block:

```json
"safety": {
  "smoke": [
    { "entity": "binary_sensor.kitchen_smoke", "name": "Kitchen" },
    "binary_sensor.hallway_smoke"
  ],
  "leak": [
    { "entity": "binary_sensor.under_sink_moisture", "name": "Under the sink" }
  ]
}
```

- Up to 16 sensors in all (smoke and leak together). "on" counts as an alarm (also "detected",
  "wet", "smoke", "leak", "alarm" or "triggered"). A sensor without a `name` uses its Home Assistant name.
- **Alarm screen**: when a sensor goes into alarm, a red screen covers whatever page is showing
  (the screensaver too) and turns the backlight up. It says what was detected (smoke, water leak
  or both), where, and since when. The X at the top right dismisses it. It comes back when another
  sensor alarms, or when the same sensor clears and alarms again. While it shows, the screensaver
  does not start and swipes do nothing.

![Safety page](screenshots/safety.png) ![Alarm screen](screenshots/alarm.png)

Status icons (Home, right of the clock, and the screensaver, top right), top to bottom:

- Alarm: green open shield when the alarm is at `home_option`, red locked shield otherwise. Needs `security`.
- Power source: whichever supplies the most power right now: yellow sun (solar), green battery
  (battery discharging), red pylon (grid import). Uses the `energy` page's `solar_power`,
  `battery_power` and `grid_power`, so it needs an `energy` page.
- Red open door: only while at least one sensor is open.
- Red smoke detector or water drop: while a `safety` sensor is in alarm (also after the alarm
  screen was dismissed).

Tapping the weather card on Home opens the Weather page (if it is in `pages`).

Page types (the order in `pages` is the swipe order; the screensaver is automatic):

| `type` | Keys | Limit |
|---|---|---|
| `home` | `tiles`: up to 8 `{entity, name, icon}`. 1-6 tiles: big tiles in 3 rows; 7-8 tiles: compact tiles in 4 rows | 1 |
| `climate` | `entity`, `name`, optional `room_temperature` (sensor) | 2 |
| `lights` | `name`, `tiles`: up to 8 `{entity, name, icon}` | 2 |
| `bedlight` | `entity`, `name`, optional `colors` (8 × `{name, color:"#RRGGBB"}`), `presets` (2 × `{name, color, brightness}`) | 2 |
| `calendar` | optional `entity` (overrides top level) | 1 |
| `weather` | optional `entity` (overrides top level), optional `radar` (see Rain radar below) | 1 |
| `energy` | `solar_power`, `home_power`, `battery_soc`, `battery_power`, `grid_power`, `used_today`, `solar_today`, `bought_today`, `used_yesterday`, `power_unit` ("W" or "kW"), `battery_charge_negative` | 1 |
| `station` | Weather station, one entity per value: `temperature`, `feels_like`, `humidity`, `dew_point`, `wind_speed`, `wind_gust`, `wind_direction` (degrees), `wind_cardinal` (optional text like "WSW"; otherwise worked out from the degrees), `rain_today`, `rain_rate`, `pressure`, `uv_index`, `heat_index`, `battery`; optional `name`, `wind_unit` ("kn"), `pressure_unit` ("hPa"), `rain_unit` ("mm") | 1 |
| `security` | No keys: uses the top-level `security` block. Alarm status with an Arm/Disarm button and the list of open doors and windows | 1 |
| `safety` | No keys: uses the top-level `safety` block. All clear / Smoke / Leak status and every sensor with its state (alarms first, then sensors with no signal) | 1 |
| `camera` | `cameras`: up to 2 `{entity, name}`, `buttons`: up to 2 `{entity, name, icon}`, `refresh_seconds` (how often the picture updates while playing; the feed only starts when PLAY is tapped and stops when you leave the page) | 1 |

## Screen list

Swipe up on any page to see all pages as a grid of app-style icons: a rounded square tinted in
the page's colour with the page's name below, in JSON order. The page on screen has a solid
square. Tap one to open it; swipe down to go back to Home.

Every page type takes three optional keys for its icon in the list:

| Key | What it does | Default |
|---|---|---|
| `icon` | Icon name (see Icons below) | per page type: home, air-conditioner, lightbulb-group, bed, calendar, weather-partly-cloudy, weather-windy (station), solar-power, cctv, shield-home, smoke-detector |
| `color` | `"#RRGGBB"`: the icon's colour; the square is the same colour at 15%, solid for the page on screen | Home #EEF1F4, AC #4FB3FF, lights and bed lights #FFB547, calendar/weather/station #7CC4FF, energy and safety #5BD68A, camera #C9B6FF, security #FF8A7D |
| `short_name` | A shorter label for the list only | the page's `name`, or the page type's name such as "Calendar" |

```json
{ "type": "climate", "entity": "climate.bedroom_ac", "name": "Bedroom air conditioner", "short_name": "Bedroom AC", "color": "#4FB3FF" }
```

The default icons are drawn at 32 px; any other `icon` is drawn at 24 px unless you add it to
the `icon_32` font in `bedside-common.yaml`.

![Screen list](screenshots/screen-list.png) ![Swiping up](screenshots/swipe-up.png)

Tiles and camera buttons toggle any entity (light, switch, fan, siren, cover...). Scenes and
scripts are run, buttons are pressed, and a climate tile turns the AC on/off.

Icons: any of the ~700 Material Design Icons in the "Home Automation" group (browse them at
https://pictogrammers.com/library/mdi/category/home-automation/), written with or without
`mdi:`, e.g. `"icon": "mdi:ceiling-fan-light"`. The full list of names is in [`icons.txt`](icons.txt).
If you leave `icon` out, the tile uses the icon you set for that entity in Home Assistant; if it
has none there, it gets one that matches the entity type. An unknown name shows a light bulb.

The JSON must stay under about 7.9 KB.

## Rain radar

With a `radar` block on the weather page, the Weather page gets a **Rain radar** button. It
opens a panel over the page with the latest rain radar from [RainViewer](https://www.rainviewer.com/api.html)
(one still picture, no animation), the time of that picture, a light-to-heavy colour key and a
white ring on the configured point. Close it with X, a tap outside the panel, or by leaving the
page (the screensaver too). Swipes do nothing while it is open.

```json
{ "type": "weather", "radar": { "latitude": 51.5074, "longitude": -0.1278, "map": "/local/bedside/radar-map.png", "refresh_minutes": 5 } }
```

| Key | Meaning | Default |
|---|---|---|
| `latitude`, `longitude` | Centre of the map (required) | none |
| `map` | Base map PNG: a path on Home Assistant (`/local/...`) or a full URL. Without it the rain shows on a plain dark background | none |
| `refresh_minutes` | The picture reloads when the panel opens if it is older than this, and every this many minutes while it stays open | 5 |

![Rain radar panel](screenshots/radar.png)

- The screen downloads straight from the internet: `api.rainviewer.com` (which radar picture is
  newest) and `tilecache.rainviewer.com` (the picture), over plain http (a TLS session needs a
  big block of internal RAM that is often gone after hours of running), and over https without a
  certificate check only if http fails.
- If a reload fails, the last picture stays up, its time turns amber with "not updated", and the
  screen tries again a minute later.
- RainViewer's free API gives zoom 7 at most and only its "Universal Blue" colours. The screen
  asks for a 512 px picture, which has zoom 8 detail: about 270 x 140 km near the equator, less
  further north.
- **Base map**: [`tools/radar_map.py`](../tools/radar_map.py) draws a 512 x 512 dark land/sea map
  centred on the same point, with place names. Make a new one whenever you change
  `latitude`/`longitude`:
  `pip install pillow numpy global-land-mask`, then
  `python3 tools/radar_map.py --lat 51.5074 --lon -0.1278 --out radar-map.png --label "London,51.53,-0.10"`
  (one `--label "Name,lat,lon"` per place; `--font Montserrat.ttf` to match the screen's font).
  Land comes from a 1 km land mask, so small islands look a little blocky.

## Limits that need a code change

- More than 8 home tiles, 8 tiles per lights page, or 2 of a repeated page type.
- New icons or page types.
- Changing the Home Assistant address or the device's API key.

A complete example is in [`config/example.json`](../config/example.json).

## Touch and swipes

- **Changing pages**: drag sideways across `swipe_distance` % of the screen width (70% by
  default). While you drag, a tab with an arrow grows from the edge the next page comes from;
  it turns blue once the drag is long enough, and the page changes when you lift your finger.
  Drag back before lifting to cancel.
- **Screen list and Home**: drag up across `swipe_distance` % of the screen height to open the
  screen list; drag down to go to Home from any page (this also closes the list). A tab with the
  list or Home icon grows from the bottom or top edge while you drag. Drags that are more
  sideways than up/down still turn pages. Swipes do nothing on the screensaver, the alarm screen
  or the radar panel.
- **Taps**: a touch counts as a tap if the finger moves less than about 28 px. A touch that
  turns into a page drag never presses the button it started on.
- **Waiting for Home Assistant**: after a tap, three pulsing dots show on the control until
  Home Assistant reports that entity again (at most 4 seconds).

![Dragging to the next page](screenshots/swipe.png) ![Tap waiting for Home Assistant](screenshots/tap-waiting.png)

