// Bedside screen UI engine.
//
// The firmware is the same for every bedside screen. Which pages are shown, in which
// order, and which Home Assistant entities they control all come from a JSON file that
// the screen downloads from Home Assistant (see README.md). The JSON is cached in flash,
// so the screen boots straight into its last layout even when Home Assistant is down.
//
// The whole UI is built here in C++ so that page types can repeat (two AC pages, two
// light grids...) without duplicating YAML. The YAML file wires this engine to ESPHome:
// fonts, Home Assistant actions, the HTTP download and the camera image.
#pragma once

#include "esphome.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace bs {

using namespace esphome;

// ------------------------------------------------------------------ colours
static const uint32_t C_BG = 0x0F1216;
static const uint32_t C_TILE = 0x1A1F26;
static const uint32_t C_TILE2 = 0x242B34;
static const uint32_t C_PANEL = 0x151A20;
static const uint32_t C_LINE = 0x2A323D;  // thin outlines
static const uint32_t C_TEXT = 0xEEF1F4;
static const uint32_t C_MUTED = 0x9AA4B1;
static const uint32_t C_DIM = 0x3A424D;
static const uint32_t C_AMBER = 0xFFB547;
static const uint32_t C_ON_TEXT = 0x261A00;
static const uint32_t C_BLUE = 0x4FB3FF;
static const uint32_t C_BLUE_TEXT = 0x04121F;
static const uint32_t C_SKY = 0x7CC4FF;
static const uint32_t C_GREEN = 0x5BD68A;
static const uint32_t C_RED = 0xFF8A7D;
static const uint32_t C_OK = 0x3DDC84;     // alarm off / power from battery
static const uint32_t C_ALERT = 0xFF6369;  // alarm armed / something open / power from grid
static const uint32_t C_ALERT_BG = 0xE5484D;

// ------------------------------------------------------------------ pages
// The order must match the order of the pages in bedside-common.yaml.
enum Page {
  P_HOME = 0,
  P_CLIMATE1,
  P_CLIMATE2,
  P_LIGHTS1,
  P_LIGHTS2,
  P_BED1,
  P_BED2,
  P_CALENDAR,
  P_WEATHER,
  P_STATION,
  P_ENERGY,
  P_CAMERA,
  P_SECURITY,
  P_SAFETY,
  P_SAVER,
  P_COUNT
};

// ------------------------------------------------------------------ hooks set from YAML
struct Hooks {
  std::function<void(const std::string &, const std::string &)> entity_action;  // action, entity
  std::function<void(const std::string &, float)> set_temperature;
  std::function<void(const std::string &, const std::string &)> set_hvac_mode;
  std::function<void(const std::string &, const std::string &)> set_fan_mode;
  std::function<void(const std::string &, int, int, int, int)> light_color;  // entity, r, g, b, brightness %
  std::function<void(const std::string &, int)> light_brightness;            // entity, brightness %
  std::function<void(size_t, int)> show_page;                                // page index, direction
  std::function<void()> stop_camera;                                       // drop frames in flight
  std::function<void(const std::string &)> fetch_camera;                     // full url
  std::function<void()> fetch_calendar;
  std::function<void()> fetch_forecast;
  std::function<void(float)> set_backlight;  // 0..1
  std::function<void(float)> fade_level;     // 0..1 on top of the backlight, while a page fades
  std::function<void(int)> set_rotation;
  std::function<void(const std::string &, const std::string &)> select_option;  // entity, option
  std::function<void(const std::string &, double, double)> fetch_radar;          // base map url, lat, lon
};
inline Hooks hooks;

struct Fonts {
  const lv_font_t *f12, *f14, *f16, *f20, *f28, *f40, *f48;  // Montserrat (LVGL built-in)
  const lv_font_t *clock60, *clock120;                 // big digits
  const lv_font_t *icon18, *icon24, *icon44;           // Material Design Icons
  const lv_font_t *icon32 = nullptr;                   // screen list page icons only
};
inline Fonts fonts;

// Copy of a font that takes the letters it does not have (Hebrew) from another one. The
// built-in fonts are constants in flash, so their fallback cannot be set directly.
inline const lv_font_t *with_fallback(const lv_font_t &base, const lv_font_t *fallback) {
  auto *f = new lv_font_t(base);  // lives as long as the UI
  f->fallback = fallback;
  return f;
}

inline lv_obj_t *screens[P_COUNT] = {};
inline esphome::time::RealTimeClock *clock_src = nullptr;
inline std::string ha_url;  // e.g. http://192.168.1.10:8123 (no trailing slash)

// ------------------------------------------------------------------ icons
// Material Design Icons code points (https://pictogrammers.com/library/mdi/).
// Every icon used here must also be listed in the icon font's glyphs in the YAML.
struct IconName {
  const char *name;
  const char *glyph;
};
// Sorted by name (binary search). All "Home Automation" icons of MDI plus a few extras;
// generated from https://raw.githubusercontent.com/Templarian/MaterialDesign/master/meta.json.
// Only the 18 and 24 px icon fonts carry all of them (see bedside-common.yaml).
static const IconName ICONS[] = {
    {"account", "\U000F0004"},
    {"account-group", "\U000F0849"},
    {"account-plus", "\U000F0014"},
    {"air-conditioner", "\U000F001B"},
    {"air-filter", "\U000F0D43"},
    {"air-humidifier", "\U000F1099"},
    {"air-humidifier-off", "\U000F1466"},
    {"air-purifier", "\U000F0D44"},
    {"air-purifier-off", "\U000F1B57"},
    {"alarm-light", "\U000F078F"},
    {"alarm-light-off", "\U000F171E"},
    {"alarm-light-off-outline", "\U000F171F"},
    {"alarm-light-outline", "\U000F0BEA"},
    {"alarm-panel", "\U000F15C4"},
    {"alarm-panel-outline", "\U000F15C5"},
    {"amplifier", "\U000F0030"},
    {"arrow-left-right", "\U000F0E73"},
    {"arrow-oscillating", "\U000F1C91"},
    {"arrow-oscillating-off", "\U000F1C92"},
    {"audio-video", "\U000F093D"},
    {"audio-video-off", "\U000F11B6"},
    {"awning", "\U000F1B87"},
    {"awning-outline", "\U000F1B88"},
    {"baby-carriage", "\U000F068F"},
    {"balcony", "\U000F1817"},
    {"bathtub", "\U000F1818"},
    {"bathtub-outline", "\U000F1819"},
    {"battery", "\U000F0079"},
    {"battery-10", "\U000F007A"},
    {"battery-20", "\U000F007B"},
    {"battery-30", "\U000F007C"},
    {"battery-40", "\U000F007D"},
    {"battery-50", "\U000F007E"},
    {"battery-60", "\U000F007F"},
    {"battery-70", "\U000F0080"},
    {"battery-80", "\U000F0081"},
    {"battery-90", "\U000F0082"},
    {"battery-alert", "\U000F0083"},
    {"battery-charging", "\U000F0084"},
    {"battery-charging-100", "\U000F0085"},
    {"battery-charging-20", "\U000F0086"},
    {"battery-charging-30", "\U000F0087"},
    {"battery-charging-40", "\U000F0088"},
    {"battery-charging-60", "\U000F0089"},
    {"battery-charging-80", "\U000F008A"},
    {"battery-charging-90", "\U000F008B"},
    {"battery-charging-wireless", "\U000F0807"},
    {"battery-charging-wireless-10", "\U000F0808"},
    {"battery-charging-wireless-20", "\U000F0809"},
    {"battery-charging-wireless-30", "\U000F080A"},
    {"battery-charging-wireless-40", "\U000F080B"},
    {"battery-charging-wireless-50", "\U000F080C"},
    {"battery-charging-wireless-60", "\U000F080D"},
    {"battery-charging-wireless-70", "\U000F080E"},
    {"battery-charging-wireless-80", "\U000F080F"},
    {"battery-charging-wireless-90", "\U000F0810"},
    {"battery-charging-wireless-alert", "\U000F0811"},
    {"battery-charging-wireless-outline", "\U000F0812"},
    {"battery-clock", "\U000F19E5"},
    {"battery-clock-outline", "\U000F19E6"},
    {"battery-minus-variant", "\U000F008C"},
    {"battery-negative", "\U000F008D"},
    {"battery-outline", "\U000F008E"},
    {"battery-plus-variant", "\U000F008F"},
    {"battery-positive", "\U000F0090"},
    {"battery-unknown", "\U000F0091"},
    {"bed", "\U000F02E3"},
    {"bed-double", "\U000F0FD4"},
    {"bed-double-outline", "\U000F0FD3"},
    {"bed-empty", "\U000F08A0"},
    {"bed-king", "\U000F0FD2"},
    {"bed-king-outline", "\U000F0FD1"},
    {"bed-outline", "\U000F0099"},
    {"bed-queen", "\U000F0FD0"},
    {"bed-queen-outline", "\U000F0FDB"},
    {"bed-single", "\U000F106D"},
    {"bed-single-outline", "\U000F106E"},
    {"bell", "\U000F009A"},
    {"bell-outline", "\U000F009C"},
    {"blender", "\U000F0CEB"},
    {"blender-outline", "\U000F181A"},
    {"blinds", "\U000F00AC"},
    {"blinds-horizontal", "\U000F1A2B"},
    {"blinds-horizontal-closed", "\U000F1A2C"},
    {"blinds-open", "\U000F1011"},
    {"blinds-vertical", "\U000F1A2D"},
    {"blinds-vertical-closed", "\U000F1A2E"},
    {"book-open-variant", "\U000F14F7"},
    {"boom-gate", "\U000F0E86"},
    {"boom-gate-outline", "\U000F0E8B"},
    {"boom-gate-up", "\U000F17F9"},
    {"boom-gate-up-outline", "\U000F17FA"},
    {"boombox", "\U000F05DC"},
    {"brightness-7", "\U000F00E0"},
    {"buffet", "\U000F0578"},
    {"bulkhead-light", "\U000F1A2F"},
    {"bunk-bed", "\U000F1302"},
    {"bunk-bed-outline", "\U000F0097"},
    {"cabin-a-frame", "\U000F188C"},
    {"calendar", "\U000F00ED"},
    {"camera", "\U000F0100"},
    {"camera-control", "\U000F0B69"},
    {"camera-iris", "\U000F0104"},
    {"camera-off", "\U000F05DF"},
    {"camera-outline", "\U000F0D5D"},
    {"camera-switch", "\U000F0108"},
    {"candelabra", "\U000F17D2"},
    {"candelabra-fire", "\U000F17D3"},
    {"candle", "\U000F05E2"},
    {"car", "\U000F010B"},
    {"car-electric", "\U000F0B6C"},
    {"caravan", "\U000F07AD"},
    {"cast", "\U000F0118"},
    {"cast-connected", "\U000F0119"},
    {"cast-off", "\U000F078A"},
    {"cast-variant", "\U000F001F"},
    {"cat", "\U000F011B"},
    {"cctv", "\U000F07AE"},
    {"cctv-off", "\U000F185F"},
    {"ceiling-fan", "\U000F1797"},
    {"ceiling-fan-light", "\U000F1798"},
    {"ceiling-light", "\U000F0769"},
    {"ceiling-light-multiple", "\U000F18DD"},
    {"ceiling-light-multiple-outline", "\U000F18DE"},
    {"ceiling-light-outline", "\U000F17C7"},
    {"chair-rolling", "\U000F0F48"},
    {"chandelier", "\U000F1793"},
    {"clock-digital", "\U000F0E97"},
    {"cloud-print", "\U000F0165"},
    {"cloud-print-outline", "\U000F0166"},
    {"coach-lamp", "\U000F1020"},
    {"coach-lamp-variant", "\U000F1A37"},
    {"coat-rack", "\U000F109E"},
    {"coffee-maker", "\U000F109F"},
    {"coffee-maker-check", "\U000F1931"},
    {"coffee-maker-check-outline", "\U000F1932"},
    {"coffee-maker-outline", "\U000F181B"},
    {"connection", "\U000F1616"},
    {"countertop", "\U000F181C"},
    {"countertop-outline", "\U000F181D"},
    {"cradle", "\U000F198B"},
    {"cradle-outline", "\U000F1991"},
    {"cupboard", "\U000F0F46"},
    {"cupboard-outline", "\U000F0F47"},
    {"curtains", "\U000F1846"},
    {"curtains-closed", "\U000F1847"},
    {"desk", "\U000F1239"},
    {"desk-lamp", "\U000F095F"},
    {"desk-lamp-off", "\U000F1B1F"},
    {"desk-lamp-on", "\U000F1B20"},
    {"desktop-classic", "\U000F07C0"},
    {"desktop-tower", "\U000F01C5"},
    {"devices", "\U000F0FB0"},
    {"disc-player", "\U000F0960"},
    {"dishwasher", "\U000F0AAC"},
    {"dishwasher-alert", "\U000F11B8"},
    {"dishwasher-off", "\U000F11B9"},
    {"dog", "\U000F0A43"},
    {"door", "\U000F081A"},
    {"door-closed", "\U000F081B"},
    {"door-closed-cancel", "\U000F1C93"},
    {"door-closed-lock", "\U000F10AF"},
    {"door-open", "\U000F081C"},
    {"door-sliding", "\U000F181E"},
    {"door-sliding-lock", "\U000F181F"},
    {"door-sliding-open", "\U000F1820"},
    {"doorbell", "\U000F12E6"},
    {"doorbell-video", "\U000F0869"},
    {"dresser", "\U000F0F4A"},
    {"dresser-outline", "\U000F0F4B"},
    {"ev-station", "\U000F05F1"},
    {"exit-run", "\U000F0A48"},
    {"eye", "\U000F0208"},
    {"eye-off", "\U000F0209"},
    {"fan", "\U000F0210"},
    {"fan-alert", "\U000F146C"},
    {"fan-chevron-down", "\U000F146D"},
    {"fan-chevron-up", "\U000F146E"},
    {"fan-clock", "\U000F1A3A"},
    {"fan-minus", "\U000F1470"},
    {"fan-off", "\U000F081D"},
    {"fan-plus", "\U000F146F"},
    {"fan-remove", "\U000F1471"},
    {"fan-speed-1", "\U000F1472"},
    {"fan-speed-2", "\U000F1473"},
    {"fan-speed-3", "\U000F1474"},
    {"faucet", "\U000F1B29"},
    {"faucet-variant", "\U000F1B2A"},
    {"fence", "\U000F179A"},
    {"fence-electric", "\U000F17F6"},
    {"fire", "\U000F0238"},
    {"fire-alert", "\U000F15D7"},
    {"fire-circle", "\U000F1807"},
    {"fire-extinguisher", "\U000F0EF2"},
    {"fire-off", "\U000F1722"},
    {"fireplace", "\U000F0E2E"},
    {"fireplace-off", "\U000F0E2F"},
    {"fish", "\U000F023A"},
    {"flash-triangle", "\U000F1B1D"},
    {"flash-triangle-outline", "\U000F1B1E"},
    {"floor-lamp", "\U000F08DD"},
    {"floor-lamp-dual", "\U000F1040"},
    {"floor-lamp-dual-outline", "\U000F17CE"},
    {"floor-lamp-outline", "\U000F17C8"},
    {"floor-lamp-torchiere", "\U000F1747"},
    {"floor-lamp-torchiere-outline", "\U000F17D6"},
    {"floor-lamp-torchiere-variant", "\U000F1041"},
    {"floor-lamp-torchiere-variant-outline", "\U000F17CF"},
    {"floor-plan", "\U000F0821"},
    {"flower", "\U000F024A"},
    {"folder-home", "\U000F10B5"},
    {"folder-home-outline", "\U000F10B6"},
    {"fountain", "\U000F096B"},
    {"fridge", "\U000F0290"},
    {"fridge-alert", "\U000F11B1"},
    {"fridge-alert-outline", "\U000F11B2"},
    {"fridge-bottom", "\U000F0292"},
    {"fridge-industrial", "\U000F15EE"},
    {"fridge-industrial-alert", "\U000F15EF"},
    {"fridge-industrial-alert-outline", "\U000F15F0"},
    {"fridge-industrial-off", "\U000F15F1"},
    {"fridge-industrial-off-outline", "\U000F15F2"},
    {"fridge-industrial-outline", "\U000F15F3"},
    {"fridge-off", "\U000F11AF"},
    {"fridge-off-outline", "\U000F11B0"},
    {"fridge-outline", "\U000F028F"},
    {"fridge-top", "\U000F0291"},
    {"fridge-variant", "\U000F15F4"},
    {"fridge-variant-alert", "\U000F15F5"},
    {"fridge-variant-alert-outline", "\U000F15F6"},
    {"fridge-variant-off", "\U000F15F7"},
    {"fridge-variant-off-outline", "\U000F15F8"},
    {"fridge-variant-outline", "\U000F15F9"},
    {"gamepad", "\U000F0296"},
    {"gamepad-outline", "\U000F1919"},
    {"gamepad-variant", "\U000F0297"},
    {"garage", "\U000F06D9"},
    {"garage-alert", "\U000F0872"},
    {"garage-alert-variant", "\U000F12D5"},
    {"garage-lock", "\U000F17FB"},
    {"garage-open", "\U000F06DA"},
    {"garage-open-variant", "\U000F12D4"},
    {"garage-variant", "\U000F12D3"},
    {"garage-variant-lock", "\U000F17FC"},
    {"gas-burner", "\U000F1A1B"},
    {"gate", "\U000F0299"},
    {"gate-alert", "\U000F17F8"},
    {"gate-arrow-left", "\U000F17F7"},
    {"gate-arrow-right", "\U000F1169"},
    {"gate-open", "\U000F116A"},
    {"gauge", "\U000F029A"},
    {"gauge-empty", "\U000F0873"},
    {"gauge-full", "\U000F0874"},
    {"gauge-low", "\U000F0875"},
    {"generator-mobile", "\U000F1C8A"},
    {"generator-portable", "\U000F1C8B"},
    {"generator-stationary", "\U000F1C8C"},
    {"globe-light", "\U000F066F"},
    {"globe-light-outline", "\U000F12D7"},
    {"greenhouse", "\U000F002D"},
    {"hanger", "\U000F02C8"},
    {"hdmi-port", "\U000F1BB8"},
    {"heart", "\U000F02D1"},
    {"heat-pump", "\U000F1A43"},
    {"heat-pump-outline", "\U000F1A44"},
    {"heat-wave", "\U000F1A45"},
    {"heating-coil", "\U000F1AAF"},
    {"home", "\U000F02DC"},
    {"home-account", "\U000F0826"},
    {"home-alert", "\U000F087B"},
    {"home-alert-outline", "\U000F15D0"},
    {"home-analytics", "\U000F0EBA"},
    {"home-automation", "\U000F07D1"},
    {"home-battery", "\U000F1901"},
    {"home-battery-outline", "\U000F1902"},
    {"home-circle", "\U000F07D2"},
    {"home-circle-outline", "\U000F104D"},
    {"home-city", "\U000F0D15"},
    {"home-city-outline", "\U000F0D16"},
    {"home-clock", "\U000F1A12"},
    {"home-clock-outline", "\U000F1A13"},
    {"home-edit", "\U000F1159"},
    {"home-edit-outline", "\U000F115A"},
    {"home-export-outline", "\U000F0F9B"},
    {"home-flood", "\U000F0EFA"},
    {"home-floor-0", "\U000F0DD2"},
    {"home-floor-1", "\U000F0D80"},
    {"home-floor-2", "\U000F0D81"},
    {"home-floor-3", "\U000F0D82"},
    {"home-floor-a", "\U000F0D83"},
    {"home-floor-b", "\U000F0D84"},
    {"home-floor-g", "\U000F0D85"},
    {"home-floor-l", "\U000F0D86"},
    {"home-floor-negative-1", "\U000F0DD3"},
    {"home-group", "\U000F0DD4"},
    {"home-group-minus", "\U000F19C1"},
    {"home-group-plus", "\U000F19C0"},
    {"home-group-remove", "\U000F19C2"},
    {"home-heart", "\U000F0827"},
    {"home-import-outline", "\U000F0F9C"},
    {"home-lightbulb", "\U000F1251"},
    {"home-lightbulb-outline", "\U000F1252"},
    {"home-lightning-bolt", "\U000F1903"},
    {"home-lightning-bolt-outline", "\U000F1904"},
    {"home-lock", "\U000F08EB"},
    {"home-lock-open", "\U000F08EC"},
    {"home-map-marker", "\U000F05F8"},
    {"home-minus", "\U000F0974"},
    {"home-minus-outline", "\U000F13D5"},
    {"home-modern", "\U000F02DD"},
    {"home-off", "\U000F1A46"},
    {"home-off-outline", "\U000F1A47"},
    {"home-outline", "\U000F06A1"},
    {"home-percent-outline", "\U000F1C7D"},
    {"home-plus", "\U000F0975"},
    {"home-plus-outline", "\U000F13D6"},
    {"home-remove", "\U000F1247"},
    {"home-remove-outline", "\U000F13D7"},
    {"home-roof", "\U000F112B"},
    {"home-search", "\U000F13B0"},
    {"home-search-outline", "\U000F13B1"},
    {"home-silo", "\U000F1BA0"},
    {"home-silo-outline", "\U000F1BA1"},
    {"home-sound-in", "\U000F1C2F"},
    {"home-sound-in-outline", "\U000F1C30"},
    {"home-sound-out", "\U000F1C31"},
    {"home-sound-out-outline", "\U000F1C32"},
    {"home-switch", "\U000F1794"},
    {"home-switch-outline", "\U000F1795"},
    {"home-thermometer", "\U000F0F54"},
    {"home-thermometer-outline", "\U000F0F55"},
    {"home-variant", "\U000F02DE"},
    {"home-variant-outline", "\U000F0BA7"},
    {"hoop-house", "\U000F0E56"},
    {"hvac", "\U000F1352"},
    {"hvac-off", "\U000F159E"},
    {"image-frame", "\U000F0E49"},
    {"induction", "\U000F184C"},
    {"iron", "\U000F1824"},
    {"iron-board", "\U000F1838"},
    {"iron-outline", "\U000F1825"},
    {"kettle", "\U000F05FA"},
    {"kettle-alert", "\U000F1317"},
    {"kettle-alert-outline", "\U000F1318"},
    {"kettle-off", "\U000F131B"},
    {"kettle-off-outline", "\U000F131C"},
    {"kettle-outline", "\U000F0F56"},
    {"kettle-steam", "\U000F1319"},
    {"kettle-steam-outline", "\U000F131A"},
    {"key-chain", "\U000F1574"},
    {"key-chain-variant", "\U000F1575"},
    {"lamp", "\U000F06B5"},
    {"lamp-outline", "\U000F17D0"},
    {"lamps", "\U000F1576"},
    {"lamps-outline", "\U000F17D1"},
    {"laptop", "\U000F0322"},
    {"lava-lamp", "\U000F07D5"},
    {"led-off", "\U000F032B"},
    {"led-on", "\U000F032C"},
    {"led-outline", "\U000F032D"},
    {"led-strip", "\U000F07D6"},
    {"led-strip-variant", "\U000F1051"},
    {"led-strip-variant-off", "\U000F1A4B"},
    {"led-variant-off", "\U000F032E"},
    {"led-variant-on", "\U000F032F"},
    {"led-variant-outline", "\U000F0330"},
    {"light-flood-down", "\U000F1987"},
    {"light-flood-up", "\U000F1988"},
    {"light-recessed", "\U000F179B"},
    {"light-switch", "\U000F097E"},
    {"light-switch-off", "\U000F1A24"},
    {"lightbulb", "\U000F0335"},
    {"lightbulb-alert", "\U000F19E1"},
    {"lightbulb-alert-outline", "\U000F19E2"},
    {"lightbulb-auto", "\U000F1800"},
    {"lightbulb-auto-outline", "\U000F1801"},
    {"lightbulb-cfl", "\U000F1208"},
    {"lightbulb-cfl-off", "\U000F1209"},
    {"lightbulb-cfl-spiral", "\U000F1275"},
    {"lightbulb-cfl-spiral-off", "\U000F12C3"},
    {"lightbulb-fluorescent-tube", "\U000F1804"},
    {"lightbulb-fluorescent-tube-outline", "\U000F1805"},
    {"lightbulb-group", "\U000F1253"},
    {"lightbulb-group-off", "\U000F12CD"},
    {"lightbulb-group-off-outline", "\U000F12CE"},
    {"lightbulb-group-outline", "\U000F1254"},
    {"lightbulb-multiple", "\U000F1255"},
    {"lightbulb-multiple-off", "\U000F12CF"},
    {"lightbulb-multiple-off-outline", "\U000F12D0"},
    {"lightbulb-multiple-outline", "\U000F1256"},
    {"lightbulb-night", "\U000F1A4C"},
    {"lightbulb-night-outline", "\U000F1A4D"},
    {"lightbulb-off", "\U000F0E4F"},
    {"lightbulb-off-outline", "\U000F0E50"},
    {"lightbulb-on", "\U000F06E8"},
    {"lightbulb-on-10", "\U000F1A4E"},
    {"lightbulb-on-20", "\U000F1A4F"},
    {"lightbulb-on-30", "\U000F1A50"},
    {"lightbulb-on-40", "\U000F1A51"},
    {"lightbulb-on-50", "\U000F1A52"},
    {"lightbulb-on-60", "\U000F1A53"},
    {"lightbulb-on-70", "\U000F1A54"},
    {"lightbulb-on-80", "\U000F1A55"},
    {"lightbulb-on-90", "\U000F1A56"},
    {"lightbulb-on-outline", "\U000F06E9"},
    {"lightbulb-outline", "\U000F0336"},
    {"lightbulb-question", "\U000F19E3"},
    {"lightbulb-question-outline", "\U000F19E4"},
    {"lightbulb-spot", "\U000F17F4"},
    {"lightbulb-spot-off", "\U000F17F5"},
    {"lightbulb-variant", "\U000F1802"},
    {"lightbulb-variant-outline", "\U000F1803"},
    {"lightning-bolt", "\U000F140B"},
    {"lightning-bolt-circle", "\U000F0820"},
    {"lightning-bolt-outline", "\U000F140C"},
    {"location-enter", "\U000F0FC4"},
    {"location-exit", "\U000F0FC5"},
    {"lock", "\U000F033E"},
    {"lock-alert", "\U000F08EE"},
    {"lock-alert-outline", "\U000F15D1"},
    {"lock-open", "\U000F033F"},
    {"lock-open-alert", "\U000F139B"},
    {"lock-open-alert-outline", "\U000F15D2"},
    {"lock-open-outline", "\U000F0340"},
    {"lock-open-variant", "\U000F0FC6"},
    {"lock-open-variant-outline", "\U000F0FC7"},
    {"lock-outline", "\U000F0341"},
    {"lock-smart", "\U000F08B2"},
    {"map-marker", "\U000F034E"},
    {"map-marker-radius", "\U000F0352"},
    {"map-marker-radius-outline", "\U000F12FC"},
    {"meter-electric", "\U000F1A57"},
    {"meter-electric-outline", "\U000F1A58"},
    {"meter-gas", "\U000F1A59"},
    {"meter-gas-outline", "\U000F1A5A"},
    {"microwave", "\U000F0C99"},
    {"microwave-off", "\U000F1423"},
    {"minus", "\U000F0374"},
    {"mirror", "\U000F11FD"},
    {"mirror-rectangle", "\U000F179F"},
    {"mirror-variant", "\U000F17A0"},
    {"molecule-co", "\U000F12FE"},
    {"molecule-co2", "\U000F07E4"},
    {"monitor", "\U000F0379"},
    {"moon-waning-crescent", "\U000F0F65"},
    {"motion-sensor", "\U000F0D91"},
    {"motion-sensor-off", "\U000F1435"},
    {"mower", "\U000F166F"},
    {"mower-bag", "\U000F1670"},
    {"mower-bag-on", "\U000F1B60"},
    {"mower-on", "\U000F1B5F"},
    {"music", "\U000F075A"},
    {"nfc-variant", "\U000F0398"},
    {"nfc-variant-off", "\U000F0E54"},
    {"outdoor-lamp", "\U000F1054"},
    {"pan", "\U000F0BB4"},
    {"paper-roll", "\U000F1157"},
    {"paper-roll-outline", "\U000F1158"},
    {"patio-heater", "\U000F0F80"},
    {"pause", "\U000F03E4"},
    {"ph", "\U000F17C5"},
    {"pine-tree", "\U000F0405"},
    {"pipe", "\U000F07E5"},
    {"pipe-disconnected", "\U000F07E6"},
    {"pipe-leak", "\U000F0889"},
    {"pipe-valve", "\U000F184D"},
    {"play", "\U000F040A"},
    {"play-pause", "\U000F040E"},
    {"plus", "\U000F0415"},
    {"pool", "\U000F0606"},
    {"pool-thermometer", "\U000F1A5F"},
    {"post-lamp", "\U000F1A60"},
    {"power", "\U000F0425"},
    {"power-plug", "\U000F06A5"},
    {"power-plug-battery", "\U000F1C3B"},
    {"power-plug-battery-outline", "\U000F1C3C"},
    {"power-plug-off", "\U000F06A6"},
    {"power-plug-off-outline", "\U000F1424"},
    {"power-plug-outline", "\U000F1425"},
    {"power-socket", "\U000F0427"},
    {"power-socket-au", "\U000F0905"},
    {"power-socket-ch", "\U000F0FB3"},
    {"power-socket-de", "\U000F1107"},
    {"power-socket-eu", "\U000F07E7"},
    {"power-socket-fr", "\U000F1108"},
    {"power-socket-jp", "\U000F1109"},
    {"power-socket-uk", "\U000F07E8"},
    {"power-socket-us", "\U000F07E9"},
    {"printer", "\U000F042A"},
    {"printer-3d", "\U000F042B"},
    {"printer-alert", "\U000F042C"},
    {"projector", "\U000F042E"},
    {"projector-off", "\U000F1A23"},
    {"projector-screen", "\U000F042F"},
    {"projector-screen-off", "\U000F180D"},
    {"projector-screen-off-outline", "\U000F180E"},
    {"projector-screen-outline", "\U000F1724"},
    {"projector-screen-variant", "\U000F180F"},
    {"projector-screen-variant-off", "\U000F1810"},
    {"projector-screen-variant-off-outline", "\U000F1811"},
    {"projector-screen-variant-outline", "\U000F1812"},
    {"radiator", "\U000F0438"},
    {"radiator-disabled", "\U000F0AD7"},
    {"radiator-off", "\U000F0AD8"},
    {"record", "\U000F044A"},
    {"record-player", "\U000F099A"},
    {"record-rec", "\U000F044B"},
    {"refresh", "\U000F0450"},
    {"remote", "\U000F0454"},
    {"robot", "\U000F06A9"},
    {"robot-mower", "\U000F11F7"},
    {"robot-mower-outline", "\U000F11F3"},
    {"robot-vacuum", "\U000F070D"},
    {"robot-vacuum-alert", "\U000F1B5D"},
    {"robot-vacuum-off", "\U000F1C01"},
    {"robot-vacuum-variant", "\U000F0908"},
    {"robot-vacuum-variant-alert", "\U000F1B5E"},
    {"robot-vacuum-variant-off", "\U000F1C02"},
    {"roller-shade", "\U000F1A6B"},
    {"roller-shade-closed", "\U000F1A6C"},
    {"router-wireless", "\U000F0469"},
    {"rug", "\U000F1475"},
    {"run-fast", "\U000F046E"},
    {"scale-bathroom", "\U000F0473"},
    {"seat", "\U000F0CC3"},
    {"seat-outline", "\U000F0CC4"},
    {"set-top-box", "\U000F099F"},
    {"shield-account", "\U000F088F"},
    {"shield-account-outline", "\U000F0A12"},
    {"shield-home", "\U000F068A"},
    {"shield-home-outline", "\U000F0CCB"},
    {"shield-lock", "\U000F099D"},
    {"shield-lock-open", "\U000F199A"},
    {"shield-lock-open-outline", "\U000F199B"},
    {"shield-lock-outline", "\U000F0CCC"},
    {"shield-moon", "\U000F1828"},
    {"shield-moon-outline", "\U000F1829"},
    {"shower", "\U000F09A0"},
    {"shower-head", "\U000F09A1"},
    {"skip-backward", "\U000F04AB"},
    {"skip-forward", "\U000F04AC"},
    {"skip-next", "\U000F04AD"},
    {"skip-previous", "\U000F04AE"},
    {"smoke-detector", "\U000F0392"},
    {"smoke-detector-alert", "\U000F192E"},
    {"smoke-detector-alert-outline", "\U000F192F"},
    {"smoke-detector-off", "\U000F1809"},
    {"smoke-detector-off-outline", "\U000F180A"},
    {"smoke-detector-outline", "\U000F1808"},
    {"smoke-detector-variant", "\U000F180B"},
    {"smoke-detector-variant-alert", "\U000F1930"},
    {"smoke-detector-variant-off", "\U000F180C"},
    {"snowflake", "\U000F0717"},
    {"snowflake-alert", "\U000F0F29"},
    {"snowflake-thermometer", "\U000F1A71"},
    {"sofa", "\U000F04B9"},
    {"sofa-outline", "\U000F156D"},
    {"sofa-single", "\U000F156E"},
    {"sofa-single-outline", "\U000F156F"},
    {"solar-panel", "\U000F0D9B"},
    {"solar-panel-large", "\U000F0D9C"},
    {"solar-power", "\U000F0A72"},
    {"solar-power-variant", "\U000F1A73"},
    {"solar-power-variant-outline", "\U000F1A74"},
    {"soundbar", "\U000F17DB"},
    {"speaker", "\U000F04C3"},
    {"speaker-message", "\U000F1B11"},
    {"speaker-off", "\U000F04C4"},
    {"speaker-wireless", "\U000F071F"},
    {"spotlight", "\U000F04C8"},
    {"spotlight-beam", "\U000F04C9"},
    {"sprinkler", "\U000F105F"},
    {"sprinkler-fire", "\U000F199D"},
    {"sprinkler-variant", "\U000F1060"},
    {"star", "\U000F04CE"},
    {"stop", "\U000F04DB"},
    {"stove", "\U000F04DE"},
    {"string-lights", "\U000F12BA"},
    {"string-lights-off", "\U000F12BB"},
    {"sun-angle", "\U000F1B27"},
    {"sun-clock", "\U000F1A77"},
    {"sun-clock-outline", "\U000F1A78"},
    {"sun-compass", "\U000F19A5"},
    {"sun-snowflake", "\U000F1796"},
    {"sun-snowflake-variant", "\U000F1A79"},
    {"sun-thermometer", "\U000F18D6"},
    {"sun-thermometer-outline", "\U000F18D7"},
    {"sun-wireless", "\U000F17FE"},
    {"sun-wireless-outline", "\U000F17FF"},
    {"table-chair", "\U000F1061"},
    {"table-furniture", "\U000F05BC"},
    {"teddy-bear", "\U000F18FB"},
    {"television", "\U000F0502"},
    {"television-ambient-light", "\U000F1356"},
    {"television-classic", "\U000F07F4"},
    {"television-classic-off", "\U000F083A"},
    {"television-guide", "\U000F0503"},
    {"television-off", "\U000F083B"},
    {"theater", "\U000F050D"},
    {"thermometer", "\U000F050F"},
    {"thermometer-alert", "\U000F0E01"},
    {"thermometer-auto", "\U000F1B0F"},
    {"thermometer-bluetooth", "\U000F1895"},
    {"thermometer-check", "\U000F1A7F"},
    {"thermometer-chevron-down", "\U000F0E02"},
    {"thermometer-chevron-up", "\U000F0E03"},
    {"thermometer-high", "\U000F10C2"},
    {"thermometer-lines", "\U000F0510"},
    {"thermometer-low", "\U000F10C3"},
    {"thermometer-minus", "\U000F0E04"},
    {"thermometer-off", "\U000F1531"},
    {"thermometer-plus", "\U000F0E05"},
    {"thermometer-water", "\U000F1A80"},
    {"thermostat", "\U000F0393"},
    {"thermostat-auto", "\U000F1B17"},
    {"thermostat-box", "\U000F0891"},
    {"thermostat-box-auto", "\U000F1B18"},
    {"toaster", "\U000F1063"},
    {"toaster-off", "\U000F11B7"},
    {"toaster-oven", "\U000F0CD3"},
    {"toggle-switch", "\U000F0521"},
    {"toggle-switch-variant", "\U000F1A25"},
    {"toggle-switch-variant-off", "\U000F1A26"},
    {"toilet", "\U000F09AB"},
    {"track-light", "\U000F0914"},
    {"transmission-tower", "\U000F0D3E"},
    {"transmission-tower-export", "\U000F192C"},
    {"transmission-tower-import", "\U000F192D"},
    {"transmission-tower-off", "\U000F19DD"},
    {"tumble-dryer", "\U000F0917"},
    {"tumble-dryer-alert", "\U000F11BA"},
    {"tumble-dryer-off", "\U000F11BB"},
    {"vacuum", "\U000F19A1"},
    {"vacuum-outline", "\U000F19A2"},
    {"valve", "\U000F1066"},
    {"valve-closed", "\U000F1067"},
    {"valve-open", "\U000F1068"},
    {"vanity-light", "\U000F11E1"},
    {"video", "\U000F0567"},
    {"video-off", "\U000F0568"},
    {"video-outline", "\U000F0BDC"},
    {"volume-high", "\U000F057E"},
    {"volume-low", "\U000F057F"},
    {"volume-medium", "\U000F0580"},
    {"volume-minus", "\U000F075E"},
    {"volume-off", "\U000F0581"},
    {"volume-plus", "\U000F075D"},
    {"wall-sconce", "\U000F091C"},
    {"wall-sconce-flat", "\U000F091D"},
    {"wall-sconce-flat-outline", "\U000F17C9"},
    {"wall-sconce-flat-variant", "\U000F041C"},
    {"wall-sconce-flat-variant-outline", "\U000F17CA"},
    {"wall-sconce-outline", "\U000F17CB"},
    {"wall-sconce-round", "\U000F0748"},
    {"wall-sconce-round-outline", "\U000F17CC"},
    {"wall-sconce-round-variant", "\U000F091E"},
    {"wall-sconce-round-variant-outline", "\U000F17CD"},
    {"wardrobe", "\U000F0F90"},
    {"wardrobe-outline", "\U000F0F91"},
    {"washing-machine", "\U000F072A"},
    {"washing-machine-alert", "\U000F11BC"},
    {"washing-machine-off", "\U000F11BD"},
    {"water", "\U000F058C"},
    {"water-boiler", "\U000F0F92"},
    {"water-boiler-alert", "\U000F11B3"},
    {"water-boiler-auto", "\U000F1B98"},
    {"water-boiler-off", "\U000F11B4"},
    {"water-circle", "\U000F1806"},
    {"water-opacity", "\U000F1855"},
    {"water-outline", "\U000F0E0A"},
    {"water-percent", "\U000F058E"},
    {"water-pump", "\U000F058F"},
    {"water-pump-off", "\U000F0F93"},
    {"water-thermometer", "\U000F1A85"},
    {"water-thermometer-outline", "\U000F1A86"},
    {"waterfall", "\U000F1849"},
    {"weather-night", "\U000F0594"},
    {"weather-sunny-alert", "\U000F0F37"},
    {"weather-sunset", "\U000F059A"},
    {"webcam", "\U000F05A0"},
    {"wind-power", "\U000F1A88"},
    {"wind-power-outline", "\U000F1A89"},
    {"wind-turbine", "\U000F0DA5"},
    {"wind-turbine-alert", "\U000F19AB"},
    {"wind-turbine-check", "\U000F19AC"},
    {"window-closed", "\U000F05AE"},
    {"window-closed-variant", "\U000F11DB"},
    {"window-open", "\U000F05B1"},
    {"window-open-variant", "\U000F11DC"},
    {"window-shutter", "\U000F111C"},
    {"window-shutter-alert", "\U000F111D"},
    {"window-shutter-auto", "\U000F1BA3"},
    {"window-shutter-cog", "\U000F1A8A"},
    {"window-shutter-open", "\U000F111E"},
    {"window-shutter-settings", "\U000F1A8B"},
};
// Short names used before the full list existed: name -> MDI name.
static const IconName ICON_ALIASES[] = {
    {"battery", "battery-charging"},
    {"boiler", "water-boiler"},
    {"book", "book-open-variant"},
    {"grid", "transmission-tower"},
    {"house-power", "home-lightning-bolt-outline"},
    {"led-strip", "led-strip-variant"},
    {"moon", "moon-waning-crescent"},
    {"siren", "alarm-light"},
    {"socket", "power-socket-eu"},
    {"solar", "solar-power"},
    {"switch", "light-switch"},
    {"tv", "television"},
    {"vacuum", "robot-vacuum"},
    {"water", "water-percent"},
};
static const char *const ICON_DEFAULT = "\U000F0335";

inline const char *icon_lookup(const char *name) {
  int lo = 0, hi = (int) (sizeof(ICONS) / sizeof(ICONS[0])) - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    int c = strcmp(name, ICONS[mid].name);
    if (c == 0) return ICONS[mid].glyph;
    if (c < 0) hi = mid - 1;
    else lo = mid + 1;
  }
  return nullptr;
}

// Accepts "ceiling-light" or "mdi:ceiling-light".
inline const char *icon(const std::string &name_in, const char *fallback = ICON_DEFAULT) {
  std::string name = name_in.rfind("mdi:", 0) == 0 ? name_in.substr(4) : name_in;
  for (auto &a : ICON_ALIASES)
    if (name == a.name) name = a.glyph;
  const char *g = icon_lookup(name.c_str());
  return g != nullptr ? g : fallback;
}

inline const char *default_icon_for(const std::string &entity) {
  auto dot = entity.find('.');
  std::string domain = dot == std::string::npos ? entity : entity.substr(0, dot);
  if (domain == "fan") return icon("fan");
  if (domain == "climate") return icon("air-conditioner");
  if (domain == "switch") return icon("socket");
  if (domain == "cover") return icon("blinds");
  if (domain == "lock") return icon("lock");
  if (domain == "media_player") return icon("speaker");
  if (domain == "siren") return icon("siren");
  if (domain == "scene" || domain == "script") return icon("home");
  return icon("lightbulb");
}

inline const char *weather_icon(const std::string &c) {
  if (c == "sunny") return "\U000F0599";
  if (c == "clear-night") return "\U000F0594";
  if (c == "partlycloudy") return "\U000F0595";
  if (c == "cloudy") return "\U000F0590";
  if (c == "rainy") return "\U000F0597";
  if (c == "pouring") return "\U000F0596";
  if (c == "lightning") return "\U000F0593";
  if (c == "lightning-rainy") return "\U000F067E";
  if (c == "snowy") return "\U000F0598";
  if (c == "snowy-rainy") return "\U000F067F";
  if (c == "fog") return "\U000F0591";
  if (c == "windy" || c == "windy-variant") return "\U000F059D";
  if (c == "hail") return "\U000F0592";
  return "\U000F05D6";
}

inline std::string weather_text(const std::string &c) {
  if (c == "partlycloudy") return "Partly cloudy";
  if (c == "clear-night") return "Clear";
  if (c == "lightning-rainy") return "Storms";
  if (c == "snowy-rainy") return "Sleet";
  if (c == "windy-variant") return "Windy";
  if (c.empty() || c == "unknown" || c == "unavailable") return "--";
  std::string s = c;
  s[0] = toupper(s[0]);
  return s;
}

// ------------------------------------------------------------------ small helpers
inline bool is_valid_state(const std::string &s) { return !s.empty() && s != "unknown" && s != "unavailable" && s != "None"; }

// Optimistic state: a tap shows the expected new state at once instead of waiting
// about a second for Home Assistant to report it. If HA reports something else, or
// nothing, within OPT_MS, the screen goes back to what HA last reported.
static const uint32_t OPT_MS = 4000;
struct Opt {
  std::string real;
  uint32_t until = 0;
};
inline bool is_on_state(const std::string &s) {
  return is_valid_state(s) && s != "off" && s != "closed" && s != "locked" && s != "idle" && s != "standby";
}
// HA reported s for a value currently shown as `shown`. Returns true if shown changed.
inline bool opt_recv(std::string &shown, Opt &o, const std::string &s) {
  o.real = s;
  if (o.until != 0) {
    if (is_on_state(s) != is_on_state(shown)) return false;  // not there yet: keep the expected state
    o.until = 0;
  }
  shown = s;
  return true;
}
inline void opt_set(std::string &shown, Opt &o, const std::string &v, uint32_t now) {
  if (o.until == 0) o.real = shown;
  shown = v;
  o.until = now + OPT_MS;
  if (o.until == 0) o.until = 1;
}
// Called every second: give up on expectations HA never confirmed.
inline bool opt_expire(std::string &shown, Opt &o, uint32_t now) {
  if (o.until == 0 || (int32_t) (now - o.until) < 0) return false;
  o.until = 0;
  shown = o.real;
  return true;
}

inline float to_f(const std::string &s) {
  if (!is_valid_state(s)) return NAN;
  char *end = nullptr;
  float v = strtof(s.c_str(), &end);
  return end == s.c_str() ? NAN : v;
}

inline std::string fmt(const char *f, ...) {
  char buf[96];
  va_list ap;
  va_start(ap, f);
  vsnprintf(buf, sizeof(buf), f, ap);
  va_end(ap);
  return buf;
}

inline std::string num(float v, int decimals = 0, const char *suffix = "") {
  if (std::isnan(v)) return std::string("--") + suffix;
  return fmt(decimals == 0 ? "%.0f%s" : "%.1f%s", v, suffix);
}

inline std::string capitalize(const std::string &s) {
  if (s.empty()) return s;
  std::string r = s;
  for (auto &c : r)
    if (c == '_') c = ' ';
  r[0] = toupper(r[0]);
  return r;
}

inline std::vector<std::string> split(const std::string &s, char sep) {
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    size_t p = s.find(sep, start);
    out.push_back(s.substr(start, p == std::string::npos ? std::string::npos : p - start));
    if (p == std::string::npos) break;
    start = p + 1;
  }
  return out;
}

inline bool parse_rgb(const std::string &s, int &r, int &g, int &b) {
  int v[3], n = 0, cur = -1;
  for (char c : s) {
    if (c >= '0' && c <= '9') {
      cur = (cur < 0 ? 0 : cur * 10) + (c - '0');
    } else if (cur >= 0) {
      if (n < 3) v[n++] = cur;
      cur = -1;
    }
  }
  if (cur >= 0 && n < 3) v[n++] = cur;
  if (n < 3) return false;
  r = v[0], g = v[1], b = v[2];
  return true;
}

inline uint32_t parse_hex(const char *s, uint32_t fallback) {
  if (s == nullptr) return fallback;
  if (*s == '#') s++;
  char *end = nullptr;
  unsigned long v = strtoul(s, &end, 16);
  return end == s ? fallback : (uint32_t) v;
}

inline std::string domain_of(const std::string &entity) {
  auto dot = entity.find('.');
  return dot == std::string::npos ? "" : entity.substr(0, dot);
}

// ------------------------------------------------------------------ LVGL builders
inline void plain(lv_obj_t *o) {
  lv_obj_set_scrollable(o, false);
  lv_obj_set_style_border_width(o, 0, 0);
  lv_obj_set_style_shadow_width(o, 0, 0);
  lv_obj_set_style_outline_width(o, 0, 0);
  lv_obj_set_style_pad_all(o, 0, 0);
}

inline lv_obj_t *box(lv_obj_t *p, int x, int y, int w, int h, uint32_t bg, int radius) {
  lv_obj_t *o = lv_obj_create(p);
  plain(o);
  lv_obj_set_clickable(o, false);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_bg_color(o, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(o, radius, 0);
  return o;
}

// Text whose first letter is Hebrew reads from right to left and starts at the right edge.
inline void set_direction(lv_obj_t *l, const char *s) {
  bool rtl = false;
  for (; *s != 0; s++) {
    uint8_t c = *s;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) break;
    if (c == 0xD6 || c == 0xD7) {  // first byte of every Hebrew letter in UTF-8
      rtl = true;
      break;
    }
  }
  if (rtl != (lv_obj_get_style_base_dir(l, LV_PART_MAIN) == LV_BASE_DIR_RTL))
    lv_obj_set_style_base_dir(l, rtl ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, 0);
}

inline lv_obj_t *label(lv_obj_t *p, const lv_font_t *font, uint32_t color, int x, int y, int w = 0,
                       const char *text = "") {
  lv_obj_t *l = lv_label_create(p);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
  lv_obj_set_pos(l, x, y);
  if (w > 0) {  // single line, cut with "..." when too long
    lv_obj_set_size(l, w, lv_font_get_line_height(font));
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  }
  lv_label_set_text(l, text);
  set_direction(l, text);
  return l;
}

// Let a label take its text colour from its parent (used inside coloured buttons).
inline lv_obj_t *inherit(lv_obj_t *l) {
  lv_obj_remove_local_style_prop(l, LV_STYLE_TEXT_COLOR, LV_PART_MAIN);
  return l;
}

// Width in px of a one-line ASCII text.
inline int text_width(const lv_font_t *f, const std::string &s) {
  int w = 0;
  for (size_t i = 0; i < s.size(); i++)
    w += lv_font_get_glyph_width(f, (uint8_t) s[i], i + 1 < s.size() ? (uint8_t) s[i + 1] : 0);
  return w;
}

inline void set_text(lv_obj_t *l, const std::string &s) {
  if (l == nullptr || strcmp(lv_label_get_text(l), s.c_str()) == 0) return;
  lv_label_set_text(l, s.c_str());
  set_direction(l, s.c_str());
}

// Sliding clock digits: when the time changes, each digit that differs slides up and fades out
// while the new one follows from below. The clock stays a normal label; for the length of the
// slide its own text is made invisible and the digits are drawn on top of it. Everything here
// works in real pixels (from the label's position and font), so it needs no scaling.
static const uint32_t CLOCK_SLIDE_MS = 500;
struct SlideClock {
  lv_obj_t *lbl;
  std::string from;  // the text sliding out (padded), empty when not sliding
  int32_t pos = 0;   // 0..1024, progress of the slide
};

// "9:59" -> " 9:59", so its characters line up with those of "10:00".
inline std::string clock_pad(const std::string &s) { return s.size() == 4 ? " " + s : s; }

// Left edge of each character of a padded time, laid out like the label does it. The missing
// first digit takes no room; its place is just left of the next one, as wide as the digit that
// the other time has there, so that digit slides in or out without crossing its neighbour.
inline void clock_layout(const lv_obj_t *l, const lv_font_t *f, const std::string &s, const std::string &other,
                         int32_t *x) {
  lv_area_t a;
  lv_obj_get_coords(l, &a);
  int32_t w = 0;
  for (size_t i = 0; i < 5; i++) {
    x[i] = w;
    if (s[i] != ' ') w += lv_font_get_glyph_width(f, (uint8_t) s[i], i < 4 ? (uint8_t) s[i + 1] : 0);
  }
  lv_text_align_t al = lv_obj_get_style_text_align(l, LV_PART_MAIN);
  int32_t room = lv_area_get_width(&a) - w;
  int32_t x0 = a.x1 + (al == LV_TEXT_ALIGN_CENTER ? room / 2 : al == LV_TEXT_ALIGN_RIGHT ? room : 0);
  for (size_t i = 0; i < 5; i++) x[i] += x0;
  if (s[0] == ' ' && other[0] != ' ') x[0] = x[1] - lv_font_get_glyph_width(f, (uint8_t) other[0], 0);
}

// The strip the digits slide in: their own height plus a little margin.
inline void clock_strip(const lv_obj_t *l, const lv_font_t *f, lv_area_t *a) {
  lv_font_glyph_dsc_t g;
  lv_font_get_glyph_dsc(f, &g, '0', 0);
  lv_obj_get_coords(l, a);
  int32_t bottom = a->y1 + f->line_height - f->base_line - g.ofs_y, m = g.box_h / 14 + 1;
  a->y2 = bottom - 1 + m;
  a->y1 = bottom - g.box_h - m;
}

inline void on_clock_event(lv_event_t *e) {
  auto *c = (SlideClock *) lv_event_get_user_data(e);
  const lv_font_t *f = lv_obj_get_style_text_font(c->lbl, LV_PART_MAIN);
  if (lv_event_get_code(e) == LV_EVENT_REFR_EXT_DRAW_SIZE) {
    // Home's clock is as wide as its text, and the old time can be wider than the new one
    bool fits = lv_obj_get_style_text_align(c->lbl, LV_PART_MAIN) != LV_TEXT_ALIGN_AUTO;
    lv_event_set_ext_draw_size(e, fits ? 0 : f->line_height / 2);
    return;
  }
  if (c->from.empty()) return;
  std::string to = clock_pad(lv_label_get_text(c->lbl));
  lv_layer_t *layer = lv_event_get_layer(e);
  lv_area_t strip, lbl, clip = layer->_clip_area;
  clock_strip(c->lbl, f, &strip);
  lv_obj_get_coords(c->lbl, &lbl);
  layer->_clip_area.y1 = std::max(clip.y1, strip.y1);
  layer->_clip_area.y2 = std::min(clip.y2, strip.y2);
  if (layer->_clip_area.y1 <= layer->_clip_area.y2) {
    int32_t x0[5], x1[5], dist = lv_area_get_height(&strip);
    clock_layout(c->lbl, f, c->from, to, x0);
    clock_layout(c->lbl, f, to, c->from, x1);
    float t = c->pos / 1024.0f;
    float p = t < 0.5f ? 4 * t * t * t : 1 - (2 - 2 * t) * (2 - 2 * t) * (2 - 2 * t) / 2;  // ease in and out
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = lv_obj_get_style_text_color(c->lbl, LV_PART_MAIN);
    auto draw = [&](char ch, int32_t x, int32_t dy, float opa) {
      if (ch == ' ') return;
      lv_point_t at = {x, lbl.y1 + dy};
      d.opa = (lv_opa_t) lroundf(opa * 255);
      lv_draw_character(layer, &d, &at, (uint8_t) ch);
    };
    for (int i = 0; i < 5; i++) {
      int32_t x = x0[i] + (int32_t) lroundf((x1[i] - x0[i]) * p);
      if (c->from[i] == to[i]) {
        draw(to[i], x, 0, 1);
      } else {
        int32_t up = (int32_t) lroundf(dist * p);
        draw(c->from[i], x, -up, 1 - p);
        draw(to[i], x, dist - up, p);
      }
    }
  }
  layer->_clip_area = clip;
}

// Give a clock label the slide. Its text is then set with set_clock().
inline SlideClock *slide_clock(lv_obj_t *l) {
  auto *c = new SlideClock{l};
  lv_obj_add_event_cb(l, on_clock_event, LV_EVENT_DRAW_POST, c);
  lv_obj_add_event_cb(l, on_clock_event, LV_EVENT_REFR_EXT_DRAW_SIZE, c);
  lv_obj_refresh_ext_draw_size(l);
  return c;
}

inline void clock_slide_step(void *var, int32_t v) {
  auto *c = (SlideClock *) var;
  c->pos = v;
  if (c->from.empty()) return;
  // redraw only the digits that change or move aside: the less to draw, the smoother
  const lv_font_t *f = lv_obj_get_style_text_font(c->lbl, LV_PART_MAIN);
  std::string to = clock_pad(lv_label_get_text(c->lbl));
  int32_t x0[5], x1[5];
  clock_layout(c->lbl, f, c->from, to, x0);
  clock_layout(c->lbl, f, to, c->from, x1);
  lv_area_t a;
  clock_strip(c->lbl, f, &a);
  int32_t m = lv_area_get_height(&a) / 10 + 1, left = INT32_MAX, right = INT32_MIN;
  for (int i = 0; i < 5; i++) {
    if (c->from[i] == to[i] && (to[i] == ' ' || x0[i] == x1[i])) continue;
    left = std::min(left, std::min(x0[i], x1[i]) - m);
    right = std::max(right, std::max(x0[i] + (c->from[i] == ' ' ? 0 : (int32_t) lv_font_get_glyph_width(f, (uint8_t) c->from[i], 0)),
                                     x1[i] + (to[i] == ' ' ? 0 : (int32_t) lv_font_get_glyph_width(f, (uint8_t) to[i], 0))) + m);
  }
  a.x1 = left;
  a.x2 = right;
  lv_obj_invalidate_area(c->lbl, &a);
}

inline void set_clock(SlideClock *c, const std::string &hm) {
  std::string old = lv_label_get_text(c->lbl);
  if (old == hm) return;
  // No slide for the first time shown ("--:--") or on a page that is not on screen.
  bool slide = old.size() >= 4 && hm.size() >= 4 && old[0] != '-' && lv_obj_is_visible(c->lbl);
  lv_anim_delete(c, clock_slide_step);
  c->from = slide ? clock_pad(old) : "";
  c->pos = 0;
  lv_label_set_text(c->lbl, hm.c_str());
  lv_obj_set_style_text_opa(c->lbl, slide ? LV_OPA_TRANSP : LV_OPA_COVER, 0);
  if (!slide) return;
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, c);
  lv_anim_set_values(&a, 0, 1024);
  lv_anim_set_duration(&a, CLOCK_SLIDE_MS);
  lv_anim_set_exec_cb(&a, clock_slide_step);
  lv_anim_set_completed_cb(&a, [](lv_anim_t *an) {
    auto *k = (SlideClock *) an->var;
    k->from.clear();
    lv_obj_set_style_text_opa(k->lbl, LV_OPA_COVER, 0);
  });
  lv_anim_start(&a);
}

inline void show(lv_obj_t *o, bool visible) {
  if (o == nullptr) return;
  if (visible)
    lv_obj_set_hidden(o, false);
  else
    lv_obj_set_hidden(o, true);
}

// Click/release dispatch: each control carries a small record with its kind and indexes.
enum Kind {
  K_TILE,
  K_CLIM_POWER,
  K_CLIM_MODE,
  K_CLIM_FAN,
  K_CLIM_STEP,
  K_BED_SWATCH,
  K_BED_STEP,
  K_BED_POWER,
  K_BED_PRESET,
  K_CAM_SELECT,
  K_CAM_BUTTON,
  K_CAM_REFRESH,
  K_GO_CALENDAR,
  K_GO_WEATHER,
  K_SEC_TOGGLE,
  K_ALERT_CLOSE,
  K_WAKE,
  K_RADAR_OPEN,
  K_RADAR_CLOSE,
  K_LIST_GO,
};
struct Tag {
  Kind kind;
  int a;
  int b;
};
void on_event(lv_event_t *e);

inline void bind(lv_obj_t *o, Kind k, int a = 0, int b = 0, lv_event_code_t code = LV_EVENT_CLICKED) {
  lv_obj_set_clickable(o, true);
  lv_obj_add_event_cb(o, on_event, code, new Tag{k, a, b});
}

inline lv_obj_t *button(lv_obj_t *p, int x, int y, int w, int h, uint32_t bg, int radius) {
  lv_obj_t *b = lv_button_create(p);
  plain(b);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, h);
  lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(b, radius, 0);
  lv_obj_set_style_bg_color(b, lv_color_hex(C_TILE2), LV_STATE_PRESSED);
  return b;
}

// ------------------------------------------------------------------ model
struct Tile {
  bool used = false;
  std::string entity, name, icon_name;
  std::string ha_icon;  // the entity's icon in Home Assistant, used when the JSON has none
  std::string state;
  Opt opt;
  float brightness = NAN;  // 0-255 for lights
  float target = NAN;      // for climate tiles
  // UI
  lv_obj_t *btn = nullptr, *icon = nullptr, *name_lbl = nullptr, *state_lbl = nullptr;
};
// group 0: home (6 tiles), group 1/2: lights pages (8 tiles each)
static const int TILE_GROUPS = 3;
static const int TILE_MAX = 8;
static const int TILE_COUNT[TILE_GROUPS] = {8, 8, 8};  // home shows up to 8 (6 = bigger tiles)
inline Tile tiles[TILE_GROUPS][TILE_MAX];
inline std::string lights_title[2] = {"Lights", "Lights"};
inline lv_obj_t *lights_title_lbl[2] = {};
inline lv_obj_t *lights_count_lbl[2] = {};

static const char *const HVAC_MODES[4] = {"cool", "dry", "fan_only", "auto"};
static const char *const HVAC_LABELS[4] = {"Cool", "Dry", "Fan", "Auto"};
static const char *const FAN_MODES[4] = {"auto", "low", "medium", "high"};
static const char *const FAN_LABELS[4] = {"Auto", "Low", "Med", "High"};

struct Climate {
  bool used = false;
  std::string entity, name, room_entity;
  std::string hvac = "off", fan;
  Opt hvac_opt;
  float target = NAN, current = NAN, room = NAN, min_t = 16, max_t = 30, step = 1;
  std::string last_mode = "cool";
  uint32_t pending_until = 0;  // ignore HA target updates right after a local change
  lv_obj_t *title = nullptr, *status = nullptr, *target_lbl = nullptr, *room_lbl = nullptr,
           *power = nullptr, *power_lbl = nullptr, *mode[4] = {}, *mode_lbl[4] = {}, *fan_btn[4] = {},
           *fan_lbl[4] = {};
};
inline Climate clim[2];

struct Bed {
  bool used = false;
  std::string entity, name;
  bool on = false;
  std::string on_s = "off";  // `on` as a state string, for Opt
  Opt on_opt;
  float brightness = NAN;
  int r = 255, g = 194, b = 122;
  uint32_t colors[8] = {0xFFC27A, 0xE8F0FF, 0xFF9A2E, 0xFF4D3D, 0xFF6FB5, 0x9B6BFF, 0x4F8DFF, 0x45D483};
  std::string color_names[8] = {"Warm", "Cool", "Amber", "Red", "Pink", "Purple", "Blue", "Green"};
  int presets_pct[2] = {5, 80};
  uint32_t presets_rgb[2] = {0xFF4D3D, 0xFFC27A};
  std::string preset_names[2] = {"Night", "Read"};
  uint32_t pending_until = 0;
  lv_obj_t *title = nullptr, *swatch[8] = {}, *swatch_lbl[8] = {}, *bar = nullptr,
           *pct_lbl = nullptr, *power = nullptr, *power_lbl = nullptr, *preset[2] = {}, *preset_lbl[2] = {};
};
inline Bed bed[2];

struct Forecast {
  std::string day, cond;
  int hi = 0, lo = 0;
  float mm = 0;
};
struct Weather {
  std::string entity, cond;
  float temp = NAN, humidity = NAN, wind = NAN, bearing = NAN, uv = NAN, pressure = NAN;
  std::string wind_unit = "km/h";
  std::vector<Forecast> days;
};
inline Weather wx;

// Rain radar panel over the Weather page (weather page JSON "radar"). The picture comes from
// bedside/radarfeed.h: RainViewer's latest radar laid over a base map JPEG from Home Assistant.
struct Radar {
  bool used = false;
  double lat = 0, lon = 0;
  std::string map;           // base map path on Home Assistant (/local/...) or a full URL
  uint32_t refresh_ms = 300000;  // fetch again while the panel stays open
  uint32_t last_fetch = 0;
  uint32_t shown_at = 0;     // when the picture on screen arrived (0: none yet)
  std::string time_text;     // that picture's radar time, "HH:MM"
  bool error_shown = false;  // the last fetch failed and the panel says so
};
inline Radar radar;
inline bool radar_shown = false;

struct CalEvent {
  std::string date, start, end, title;
  bool all_day = false;
};
inline std::string calendar_entity;
inline std::vector<CalEvent> events;

// energy keys
enum EKey { E_SOLAR, E_HOME, E_SOC, E_BATT, E_GRID, E_USED, E_SOLAR_DAY, E_BOUGHT, E_USED_YDAY, E_COUNT };
static const char *const E_JSON[E_COUNT] = {"solar_power", "home_power",     "battery_soc",
                                           "battery_power", "grid_power",    "used_today",
                                           "solar_today",   "bought_today",  "used_yesterday"};
struct Energy {
  bool used = false;
  std::string entity[E_COUNT];
  float value[E_COUNT];
  float power_scale = 0.001f;  // W -> kW
  bool battery_charge_negative = true;
  Energy() {
    for (auto &v : value) v = NAN;
  }
};
inline Energy energy;

// Weather station page: every value is its own entity.
enum SKey { S_TEMP, S_FEELS, S_HUM, S_DEW, S_WIND, S_GUST, S_DIR, S_CARD, S_RAIN, S_RATE, S_PRESS, S_UV, S_HEAT, S_BATT, S_COUNT };
static const char *const S_JSON[S_COUNT] = {"temperature", "feels_like",   "humidity",  "dew_point", "wind_speed",
                                           "wind_gust",   "wind_direction", "wind_cardinal", "rain_today", "rain_rate",
                                           "pressure",    "uv_index",     "heat_index", "battery"};
struct Station {
  bool used = false;
  std::string name = "Weather station";
  std::string entity[S_COUNT];
  std::string value[S_COUNT];
  std::string wind_unit = "kn", pressure_unit = "hPa", rain_unit = "mm";
};
inline Station station;

// Alarm and door/window sensors: the security page plus the status icons on Home and
// the screensaver.
static const int SEC_SENSORS = 16;
struct SecSensor {
  std::string entity, name, ha_name, state;
};
struct Security {
  bool used = false;  // "security" block present in the JSON
  std::string entity;  // input_select (or anything whose state is the alarm mode)
  std::string home_option = "Home", arm_option = "Armed Home";
  std::string state;
  std::string pending;  // option just sent, shown until HA confirms (or 4 s pass)
  uint32_t pending_until = 0;
  SecSensor sensors[SEC_SENSORS];
  int n_sensors = 0;
};
inline Security sec;
inline bool sec_is_home(const std::string &s) { return s == sec.home_option; }
inline const std::string &sec_shown() { return sec.pending.empty() ? sec.state : sec.pending; }
inline bool sensor_open(const SecSensor &x) { return x.state == "on" || x.state == "open"; }

// Smoke and water leak sensors: the Safety page, the red alarm screen and a status icon.
static const int SAFE_SENSORS = 16;
enum SafeKind { SK_SMOKE, SK_LEAK };
struct SafeSensor {
  std::string entity, name, ha_name, state;
  int kind = SK_SMOKE;
  bool dismissed = false;  // the X on the alarm screen was tapped for this alarm
  std::string since;       // "HH:MM" when the alarm started
};
struct Safety {
  bool used = false;  // "safety" block present in the JSON
  SafeSensor sensors[SAFE_SENSORS];
  int n = 0;
};
inline Safety safety;
// binary_sensor smoke/moisture report "on"; some integrations use their own words
inline bool safe_alarm(const std::string &s) {
  return s == "on" || s == "detected" || s == "wet" || s == "smoke" || s == "leak" || s == "alarm" ||
         s == "triggered";
}
inline bool safe_alarm(const SafeSensor &x) { return safe_alarm(x.state); }
inline std::string safe_name(const SafeSensor &x) {
  return !x.name.empty() ? x.name : !x.ha_name.empty() ? x.ha_name : x.entity;
}
inline bool alert_shown = false;  // the red alarm screen is up
// Extra MDI glyphs (not in the Home Automation set); also listed in the YAML icon fonts.
static const char *const G_SHIELD_CHECK = "\U000F0565";
static const char *const G_WATER_ALERT = "\U000F1502";
static const char *const G_CLOSE = "\U000F0156";
static const char *const G_RADAR = "\U000F0437";
static const char *const G_VIEW_GRID = "\U000F0570";        // screen list
static const char *const G_WEATHER = "\U000F0595";          // weather-partly-cloudy
static const char *const G_WINDY = "\U000F059D";            // weather-windy

// Room temperature and humidity sensors (JSON "room_temperature" / "room_humidity"),
// shown next to the weather on the screensaver.
struct Room {
  std::string temp_entity, hum_entity;
  float temp = NAN, hum = NAN;
};
inline Room room;

struct CamBtn {
  bool used = false;
  std::string entity, name, icon_name;
  std::string state;
  Opt opt;
};
struct Cam {
  bool used = false;
  std::string entity, name, picture;
};
inline Cam cams[2];
inline CamBtn cam_btns[2];
inline int cam_selected = 0;
inline uint32_t cam_refresh_ms = 5000;
inline uint32_t cam_last_fetch = 0;
inline bool cam_playing = false;  // the feed only loads after PLAY is tapped

inline std::vector<int> order = {P_HOME};
// Name and icon of each page in the screen list (swipe up). Set from the JSON: a page's
// "name" (where it has one) and optional "icon", else the defaults per page type.
inline std::string page_name[P_COUNT];
inline std::string page_icon[P_COUNT];
inline int64_t page_rgb[P_COUNT];  // JSON "color" of the page's icon, -1: the page type's colour
inline bool list_shown = false;  // the screen list is up
inline int saver_after_s = 300;
inline int page_anim_ms = 0;  // JSON "page_animation": "slide"
inline bool page_fade = true;  // JSON "page_animation": "fade" (default); "none" is instant
inline std::string greeting_name;  // JSON "greeting_name"; empty = no greeting
inline float brightness_day = 1.0f, brightness_saver = 0.3f, brightness_saver_night = 0.3f;
inline bool sun_down = false;  // sun.sun is below_horizon (between sunset and sunrise)
// At night the screensaver can be brighter while any of the JSON "night_lights" is on.
inline float brightness_saver_night_lights = 0.3f;
inline std::vector<std::string> night_lights;        // entity ids
inline std::vector<std::string> night_light_states;  // last state of each
inline bool night_lights_on() {
  for (auto &st : night_light_states)
    if (is_on_state(st)) return true;
  return false;
}
inline float saver_brightness() {
  if (!sun_down) return brightness_saver;
  return night_lights_on() ? brightness_saver_night_lights : brightness_saver_night;
}
inline bool config_loaded = false;

// UI singletons
struct HomeUI {
  lv_obj_t *clock, *date, *ev_card, *ev_time, *ev_title, *w_icon, *w_temp, *w_cond, *w_sub;
  lv_obj_t *st_col, *st_lock, *st_power, *st_door, *st_safety;  // status icons next to the clock
};
inline HomeUI home_ui;
struct SaverUI {
  lv_obj_t *greeting, *clock, *date, *w_icon, *w_temp, *w_cond, *w_sub;
  lv_obj_t *room_sep, *room_t_icon, *room_t, *room_h_icon, *room_h;  // room sensors after the weather
  lv_obj_t *st_lock, *st_power, *st_door, *st_safety;  // status icons, top right
};
inline SaverUI saver_ui;
struct CalUI {
  lv_obj_t *today_hdr, *card[2], *card_time[2], *card_title[2], *card_sub[2], *empty;
  lv_obj_t *row_time[9], *row_text[9];
};
inline CalUI cal_ui;
struct WxUI {
  lv_obj_t *place, *icon, *temp, *cond, *stat[4], *f_day[5], *f_icon[5], *f_rain[5], *f_lo[5], *f_hi[5];
};
inline WxUI wx_ui;
struct RadarUI {
  lv_obj_t *btn, *root, *time, *img, *msg, *marker;
};
inline RadarUI radar_ui;
struct EnergyUI {
  lv_obj_t *val[4], *sub[4], *bar[3], *bar_val[3], *yday;
};
inline EnergyUI en_ui;
struct CamUI {
  lv_obj_t *img, *play, *ctl, *ctl_icon, *sel_box, *sel[2], *sel_lbl[2], *btn[2], *btn_icon[2], *btn_lbl[2], *msg;
};
inline CamUI cam_ui;
struct StationUI {
  lv_obj_t *title, *batt, *temp, *feels, *hum, *dew, *ring, *dot, *speed, *unit, *dir, *deg, *gust;
  lv_obj_t *val[4], *sub[4];
};
inline StationUI st_ui;
static const int SEC_ROWS = 4;
struct SecUI {
  lv_obj_t *circle, *icon, *state, *sub, *btn, *btn_icon, *btn_lbl, *badge, *badge_lbl, *empty, *footer;
  lv_obj_t *row[SEC_ROWS], *row_icon[SEC_ROWS], *row_name[SEC_ROWS], *row_state[SEC_ROWS];
};
inline SecUI sec_ui;
static const int SAFE_ROWS = 7;
struct SafeUI {
  lv_obj_t *circle, *icon, *state, *sub, *count, *footer;
  lv_obj_t *row[SAFE_ROWS], *row_icon[SAFE_ROWS], *row_name[SAFE_ROWS], *row_state[SAFE_ROWS];
};
inline SafeUI safe_ui;
struct AlertUI {
  lv_obj_t *root, *icon, *title, *names, *since;
};
inline AlertUI alert_ui;
inline std::vector<lv_obj_t *> header_clocks;
inline std::vector<SlideClock *> slide_clocks;  // every clock: Home, screensaver, page headers
inline lv_obj_t *dots_row = nullptr;
inline lv_obj_t *dots[P_COUNT] = {};
inline lv_obj_t *status_lbl = nullptr;  // "waiting for config" on the home page
inline int current_page = P_HOME;

// ------------------------------------------------------------------ navigation
inline void render_dots() {
  if (dots_row == nullptr) return;
  int n = order.size();
  int pos = -1;
  for (int i = 0; i < n; i++)
    if (order[i] == current_page) pos = i;
  show(dots_row, pos >= 0 && n > 1 && current_page != P_SAVER && !radar_shown && !list_shown);
  for (int i = 0; i < P_COUNT; i++) {
    show(dots[i], i < n);
    if (i >= n) continue;
    lv_obj_set_width(dots[i], i == pos ? 18 : 6);
    lv_obj_set_style_bg_color(dots[i], lv_color_hex(i == pos ? C_TEXT : C_DIM), 0);
  }
}

inline void render_camera();
inline void radar_close();
inline void list_open();
inline void list_close();
inline void go_now(int page, int dir) {
  if (radar_shown) radar_close();
  if (list_shown) list_close();
  current_page = page;
  if (hooks.show_page) hooks.show_page(page, dir);
  render_dots();
  if (cam_playing || page == P_CAMERA) {  // leaving or entering the camera page stops the feed
    cam_playing = false;
    if (hooks.stop_camera) hooks.stop_camera();
    show(cam_ui.img, false);  // don't show an old frame: the page opens on PLAY
    render_camera();
  }
}

// Fading between pages. The panel redraws too slowly to blend two pages, so the backlight
// does the fade: it dips to dark, the new page is drawn unseen, and it comes back up.
static const int FADE_OUT_MS = 80, FADE_IN_MS = 170;             // page to page
static const int FADE_WAKE_OUT_MS = 150, FADE_WAKE_IN_MS = 400;  // to and from the screensaver
struct Fade {
  lv_timer_t *timer = nullptr;
  int page = -1;  // the page to change to once dark, -1: already changed
  int dir = 0;
  bool wake = false;  // the slower fade
  uint32_t start = 0;
  float level = 1.0f, from = 1.0f;  // now, and when this half of the fade began
};
inline Fade fade;

inline void fade_step(lv_timer_t *) {
  bool out = fade.page >= 0;
  int ms = out ? (fade.wake ? FADE_WAKE_OUT_MS : FADE_OUT_MS) : (fade.wake ? FADE_WAKE_IN_MS : FADE_IN_MS);
  float p = std::min(1.0f, (float) lv_tick_elaps(fade.start) / ms);
  fade.level = out ? fade.from * (1.0f - p) : p;
  hooks.fade_level(fade.level);
  if (p < 1.0f) return;
  if (out) {
    int page = fade.page;
    fade.page = -1;
    go_now(page, fade.dir);
    lv_refr_now(nullptr);  // draw all of it before the light comes back
    fade.start = lv_tick_get();
  } else {
    lv_timer_delete(fade.timer);
    fade.timer = nullptr;
  }
}

// The page on screen, or the one a fade is about to show.
inline int target_page() { return fade.page >= 0 ? fade.page : current_page; }

inline void go(int page, int dir = 0) {
  if (page < 0 || page >= P_COUNT) return;
  if (!page_fade || !hooks.fade_level) {
    go_now(page, dir);
    return;
  }
  if (page == current_page && fade.page < 0 && !radar_shown && !list_shown) return;  // already there
  bool wake = page == P_SAVER || current_page == P_SAVER;
  bool under_way = fade.page >= 0;  // still going dark: only the destination changes
  fade.page = page;
  fade.dir = dir;
  if (under_way) return;
  fade.wake = wake;
  fade.from = fade.level;
  fade.start = lv_tick_get();
  if (fade.timer == nullptr) fade.timer = lv_timer_create(fade_step, 10, nullptr);
}

inline void swipe(int dir) {  // dir +1: next page, -1: previous
  int n = order.size();
  if (n < 2) return;
  int pos = 0;
  for (int i = 0; i < n; i++)
    if (order[i] == target_page()) pos = i;
  pos = (pos + dir + n) % n;
  go(order[pos], dir);
}

// Touch handling. LVGL's own gesture detector needs a fast flick and fires on noise, so
// touches are handled here in three layers.
//
// 1. Cleaning the panel's readings (wraps the touchscreen's LVGL read callback):
//    - a reading that jumps far from the last one is held back until the next reading
//      says what it was: back near the old point means a one-off glitch (dropped);
//      staying near the new point means the panel missed a lift and this is a new
//      touch somewhere else (reported as lift + new press, so it is never a "drag");
//      still moving means a fast real drag (kept);
//    - a lift must be read twice in a row (one empty reading mid-press is a bounce), and
//      the lift keeps the last good position.
// 2. Page swipes: only a long, mostly sideways drag turns the page. The finger has to
//    travel swipe_distance % of the screen width (JSON, default 70). While dragging, a tab
//    with an arrow grows from the edge the next page comes from and turns blue once the
//    drag is long enough; the page turns when the finger lifts. Dragging back cancels.
//    Mostly up/down drags work the same way over swipe_distance % of the screen height:
//    up opens the screen list, down goes to the Home page (and closes the list).
// 3. Taps: a touch is a tap unless the finger moved more than TAP_SLOP px. As soon as a
//    touch turns into a sideways drag, the button under the finger lets go.
static const int TAP_SLOP = 28;    // px of wobble a tap may have
static const int DRAG_START = 32;  // px sideways before a touch counts as a page drag
static const int JUMP_PX = 90;     // a reading this far from the last one is suspicious
static const int SETTLE_PX = 30;   // "near" for the jump checks above
inline int swipe_pct = 70;         // JSON "swipe_distance": % of the screen width

inline lv_indev_t *touch_indev = nullptr;
inline lv_indev_read_cb_t touch_raw_read = nullptr;

struct TouchFilter {
  bool down = false;        // what LVGL was last told
  bool held = false;        // a far reading is waiting to be confirmed
  bool relift = false;      // report one lift, then press at `pending`
  int up_reads = 0;         // empty readings in a row
  lv_point_t last{0, 0};    // last point given to LVGL
  lv_point_t pending{0, 0}; // the held far reading
};
inline TouchFilter tf;

struct Gesture {
  bool down = false;
  bool moved = false;     // past TAP_SLOP: never a tap
  bool dragging = false;  // a page drag is under way
  bool vertical = false;  // ... up/down (screen list / Home) instead of sideways
  bool up = false;        // a vertical drag that started upwards
  lv_point_t start{0, 0};
  int dx = 0;             // drag length along its axis
};
inline Gesture gs;

inline int dist2(const lv_point_t &a, const lv_point_t &b) {
  int dx = a.x - b.x, dy = a.y - b.y;
  return dx * dx + dy * dy;
}

// ---- drag feedback: a tab on the screen edge
inline lv_obj_t *drag_tab = nullptr;
inline lv_obj_t *drag_arrow = nullptr;

inline int screen_w() {
  lv_obj_t *s = lv_screen_active();
  int w = s != nullptr ? lv_obj_get_width(s) : 0;
  return w > 0 ? w : 480;
}
inline int screen_h() {
  lv_obj_t *s = lv_screen_active();
  int h = s != nullptr ? lv_obj_get_height(s) : 0;
  return h > 0 ? h : 320;
}
inline int swipe_px() { return screen_w() * swipe_pct / 100; }
inline int vswipe_px() { return screen_h() * swipe_pct / 100; }

// dx: drag length so far (negative = left/up), vertical: up/down drag
inline void show_drag(int dx, bool vertical = false) {
  if (drag_tab == nullptr) {
    drag_tab = lv_obj_create(lv_layer_top());
    plain(drag_tab);
    lv_obj_set_clickable(drag_tab, false);
    lv_obj_set_style_radius(drag_tab, 18, 0);
    lv_obj_set_style_bg_opa(drag_tab, LV_OPA_COVER, 0);
    drag_arrow = lv_label_create(drag_tab);
    lv_obj_set_style_text_font(drag_arrow, fonts.f20, 0);
    lv_obj_center(drag_arrow);
  }
  if (dx == 0) {
    show(drag_tab, false);
    return;
  }
  int need = vertical ? vswipe_px() : swipe_px();
  int prog = std::min(100, std::abs(dx) * 100 / std::max(1, need));
  bool ready = prog >= 100;
  int w = 20 + 36 * prog / 100;  // 20..56 px, half of it off screen
  if (vertical) {
    // finger moving up (dx < 0) brings the screen list up from the bottom
    lv_obj_set_size(drag_tab, 76, w + 18);
    lv_obj_align(drag_tab, dx < 0 ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_TOP_MID, 0, dx < 0 ? 18 : -18);
  } else {
    // finger moving left (dx < 0) brings in the next page from the right
    lv_obj_set_size(drag_tab, w + 18, 76);
    lv_obj_align(drag_tab, dx < 0 ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, dx < 0 ? 18 : -18, 0);
  }
  lv_obj_set_style_bg_color(drag_tab, lv_color_hex(ready ? C_BLUE : C_TILE2), 0);
  lv_obj_set_style_text_color(drag_arrow, lv_color_hex(ready ? C_BLUE_TEXT : C_TEXT), 0);
  lv_obj_set_style_opa(drag_tab, (lv_opa_t) (110 + 145 * prog / 100), 0);
  if (vertical) {
    // up: the list; down: Home
    lv_obj_set_style_text_font(drag_arrow, fonts.icon24, 0);
    lv_label_set_text(drag_arrow, dx < 0 ? G_VIEW_GRID : icon("home"));
    lv_obj_align(drag_arrow, LV_ALIGN_CENTER, 0, dx < 0 ? -9 : 9);
  } else {
    lv_obj_set_style_text_font(drag_arrow, fonts.f20, 0);
    lv_label_set_text(drag_arrow, dx < 0 ? LV_SYMBOL_LEFT : LV_SYMBOL_RIGHT);
    lv_obj_align(drag_arrow, LV_ALIGN_CENTER, dx < 0 ? -9 : 9, 0);
  }
  show(drag_tab, true);
}

inline void deferred_swipe(void *dir) { swipe((int) (intptr_t) dir); }
inline void deferred_vswipe(void *up) {
  if (up != nullptr)
    list_open();
  else
    go(P_HOME);  // also closes the list
}

// ---- layer 2/3: what a touch means, fed with the cleaned points
inline void gesture_press(const lv_point_t &p) {
  gs = Gesture{};
  gs.down = true;
  gs.start = p;
}
inline void gesture_move(lv_indev_t *indev, const lv_point_t &p) {
  if (!gs.down) return;
  int dx = p.x - gs.start.x, dy = p.y - gs.start.y;
  if (dx * dx + dy * dy > TAP_SLOP * TAP_SLOP) gs.moved = true;
  if (current_page == P_SAVER || alert_shown || radar_shown) return;
  if (!gs.dragging && !list_shown && std::abs(dx) >= DRAG_START && 2 * std::abs(dx) >= 3 * std::abs(dy)) {
    gs.dragging = true;
    lv_indev_wait_release(indev);  // the button under the finger lets go and gets no click
  }
  // up opens the list (unless it is up already); down goes Home (unless there already)
  if (!gs.dragging && std::abs(dy) >= DRAG_START && 2 * std::abs(dy) >= 3 * std::abs(dx) &&
      (dy < 0 ? !list_shown : (list_shown || current_page != P_HOME))) {
    gs.dragging = true;
    gs.vertical = true;
    gs.up = dy < 0;
    lv_indev_wait_release(indev);
  }
  if (gs.dragging) {
    int d = dx;
    // a vertical drag has one direction: dragging back past the start cancels it
    if (gs.vertical) d = gs.up ? std::min(dy, 0) : std::max(dy, 0);
    gs.dx = d;
    show_drag(d, gs.vertical);
  }
}
inline void gesture_release() {
  if (!gs.down) return;
  gs.down = false;
  if (!gs.dragging) return;
  show_drag(0);
  if (gs.vertical) {
    bool ok = gs.dx < 0 ? !list_shown : (list_shown || current_page != P_HOME);
    if (ok && std::abs(gs.dx) >= vswipe_px()) lv_async_call(deferred_vswipe, gs.dx < 0 ? (void *) 1 : nullptr);
    return;
  }
  if (std::abs(gs.dx) >= swipe_px()) lv_async_call(deferred_swipe, (void *) (intptr_t) (gs.dx < 0 ? +1 : -1));
}

// ---- layer 1: the read callback wrapper
inline void touch_read(lv_indev_t *indev, lv_indev_data_t *data) {
  if (touch_raw_read != nullptr) touch_raw_read(indev, data);
  if (tf.relift) {  // second half of "missed lift": press at the new place
    tf.relift = false;
    tf.down = true;
    tf.held = false;
    tf.last = tf.pending;
    gesture_press(tf.last);
    data->state = LV_INDEV_STATE_PRESSED;
    data->point = tf.last;
    return;
  }
  if (data->state == LV_INDEV_STATE_PRESSED) {
    tf.up_reads = 0;
    lv_point_t p = data->point;
    if (!tf.down) {  // a new touch
      tf.down = true;
      tf.held = false;
      tf.last = p;
      gesture_press(p);
      return;
    }
    if (tf.held) {
      tf.held = false;
      if (dist2(p, tf.last) <= SETTLE_PX * SETTLE_PX) {
        // back where it was: the far reading was a glitch
      } else if (dist2(p, tf.pending) <= SETTLE_PX * SETTLE_PX) {
        // it stays at the new place: the panel missed a lift. End this touch here.
        tf.pending = p;
        tf.relift = true;
        tf.down = false;
        gesture_release();
        data->state = LV_INDEV_STATE_RELEASED;
        data->point = tf.last;
        return;
      } else {
        tf.last = p;  // still moving fast: a real drag
      }
    } else if (dist2(p, tf.last) > JUMP_PX * JUMP_PX) {
      tf.held = true;  // wait one reading to see what this is
      tf.pending = p;
    } else {
      tf.last = p;
    }
    data->point = tf.last;
    gesture_move(indev, tf.last);
    return;
  }
  // released
  if (!tf.down) return;
  if (++tf.up_reads < 2) {  // one empty reading: maybe a bounce, keep pressing
    data->state = LV_INDEV_STATE_PRESSED;
    data->point = tf.last;
    return;
  }
  tf.down = false;
  tf.held = false;
  data->point = tf.last;
  gesture_release();
}

inline void on_touch(lv_event_t *e) {
  // LV_EVENT_SHORT_CLICKED / LV_EVENT_CLICKED: drop it if the finger moved
  lv_indev_t *indev = (lv_indev_t *) lv_event_get_target(e);
  if ((gs.moved || gs.dragging) && current_page != P_SAVER) lv_indev_stop_processing(indev);
}

inline void install_touch_filter() {
  for (lv_indev_t *i = lv_indev_get_next(nullptr); i != nullptr; i = lv_indev_get_next(i)) {
    if (lv_indev_get_type(i) != LV_INDEV_TYPE_POINTER) continue;
    touch_indev = i;
    touch_raw_read = lv_indev_get_read_cb(i);
    lv_indev_set_read_cb(i, touch_read);
    lv_indev_add_event_cb(i, on_touch, LV_EVENT_SHORT_CLICKED, nullptr);
    lv_indev_add_event_cb(i, on_touch, LV_EVENT_CLICKED, nullptr);
    break;  // one touchscreen
  }
}

// ---- "working on it": a small spinner on a control until Home Assistant answers
struct Busy {
  lv_obj_t *obj = nullptr;
  lv_obj_t *spinner = nullptr;
  std::string entity;
  std::function<bool()> settled;  // extra check before an update counts as the answer
  uint32_t until = 0;
};
inline std::vector<Busy> busy_list;

inline void busy_end(size_t k) {
  if (busy_list[k].spinner != nullptr) lv_obj_delete(busy_list[k].spinner);
  busy_list.erase(busy_list.begin() + k);
}

inline void set_busy(lv_obj_t *obj, const std::string &entity, std::function<bool()> settled = nullptr) {
  if (obj == nullptr || entity.empty()) return;
  uint32_t until = millis() + OPT_MS;
  if (until == 0) until = 1;
  for (auto &b : busy_list)
    if (b.obj == obj) {  // tapped again: keep the spinner, wait for the new answer
      b.entity = entity;
      b.settled = settled;
      b.until = until;
      return;
    }
  // three dots that pulse in turn, on a dark pill (plain objects only, so nothing extra
  // has to be compiled into LVGL)
  int small = std::min(lv_obj_get_width(obj), lv_obj_get_height(obj));
  int dot = small >= 70 ? 5 : 4, gap = small >= 70 ? 4 : 3;
  lv_obj_t *sp = lv_obj_create(obj);
  plain(sp);
  lv_obj_set_clickable(sp, false);
  lv_obj_set_ignore_layout(sp, true);
  lv_obj_set_size(sp, 3 * dot + 2 * gap + 10, dot + 10);
  lv_obj_set_style_radius(sp, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_color(sp, lv_color_hex(0x000000), 0);
  lv_obj_set_style_bg_opa(sp, LV_OPA_40, 0);
  lv_obj_align(sp, LV_ALIGN_TOP_RIGHT, small >= 70 ? -6 : -3, small >= 70 ? 6 : 3);
  for (int k = 0; k < 3; k++) {
    lv_obj_t *d = lv_obj_create(sp);
    plain(d);
    lv_obj_set_clickable(d, false);
    lv_obj_set_size(d, dot, dot);
    lv_obj_set_pos(d, 5 + k * (dot + gap), 5);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(d, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, d);
    lv_anim_set_values(&a, LV_OPA_20, LV_OPA_COVER);
    lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_style_opa((lv_obj_t *) o, (lv_opa_t) v, 0); });
    lv_anim_set_duration(&a, 300);
    lv_anim_set_reverse_duration(&a, 300);
    lv_anim_set_reverse_delay(&a, 0);
    lv_anim_set_repeat_delay(&a, 300);
    lv_anim_set_delay(&a, k * 200);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
  }
  busy_list.push_back(Busy{obj, sp, entity, settled, until});
}

// Home Assistant sent something for this entity: that is its answer.
inline void busy_seen(const std::string &entity) {
  for (size_t k = busy_list.size(); k-- > 0;)
    if (busy_list[k].entity == entity && (!busy_list[k].settled || busy_list[k].settled())) busy_end(k);
}

// Called every second: stop spinners Home Assistant never answered.
inline void busy_tick(uint32_t now) {
  for (size_t k = busy_list.size(); k-- > 0;)
    if ((int32_t) (now - busy_list[k].until) >= 0 || (busy_list[k].settled && busy_list[k].settled())) busy_end(k);
}

// ------------------------------------------------------------------ rendering
inline std::string time_hm() {
  if (clock_src == nullptr) return "--:--";
  auto t = clock_src->now();
  if (!t.is_valid()) return "--:--";
  return t.strftime("%H:%M");
}

inline std::string today_iso() {
  if (clock_src == nullptr) return "";
  auto t = clock_src->now();
  return t.is_valid() ? t.strftime("%Y-%m-%d") : "";
}

inline void render_tile(int g, int i) {
  Tile &t = tiles[g][i];
  if (t.btn == nullptr) return;
  show(t.btn, t.used);
  if (!t.used) return;
  std::string d = domain_of(t.entity);
  bool on = is_valid_state(t.state) && t.state != "off" && t.state != "closed" && t.state != "locked" &&
            t.state != "idle" && t.state != "standby";
  if (d == "climate") on = is_valid_state(t.state) && t.state != "off";
  lv_obj_set_style_bg_color(t.btn, lv_color_hex(on ? C_AMBER : C_TILE), 0);
  uint32_t fg = on ? C_ON_TEXT : C_TEXT;
  lv_obj_set_style_text_color(t.icon, lv_color_hex(fg), 0);
  lv_obj_set_style_text_color(t.name_lbl, lv_color_hex(fg), 0);
  lv_obj_set_style_text_color(t.state_lbl, lv_color_hex(on ? 0x4A3600 : C_MUTED), 0);
  const std::string &want = !t.icon_name.empty() ? t.icon_name : t.ha_icon;
  set_text(t.icon, want.empty() ? default_icon_for(t.entity) : icon(want, default_icon_for(t.entity)));
  set_text(t.name_lbl, t.name);
  std::string s;
  if (!is_valid_state(t.state))
    s = t.state == "unavailable" ? "Unavailable" : "--";
  else if (d == "climate")
    s = on ? capitalize(t.state == "fan_only" ? "fan" : t.state) + (std::isnan(t.target) ? "" : " • " + num(t.target, 0, "°"))
           : "Off" + (std::isnan(t.target) ? std::string() : " • " + num(t.target, 0, "°"));
  else if (d == "light" && on && !std::isnan(t.brightness))
    s = "On • " + num(t.brightness * 100.0f / 255.0f, 0, "%");
  else
    s = capitalize(t.state);
  set_text(t.state_lbl, s);
}

inline void render_lights_header(int i) {
  int on = 0;
  for (int k = 0; k < TILE_COUNT[i + 1]; k++) {
    Tile &t = tiles[i + 1][k];
    if (t.used && t.state == "on") on++;
  }
  set_text(lights_title_lbl[i], lights_title[i]);
  set_text(lights_count_lbl[i], on == 0 ? "All off" : fmt("%d on", on));
}

inline void render_climate(int i) {
  Climate &c = clim[i];
  if (c.target_lbl == nullptr) return;
  set_text(c.title, c.name);
  bool on = is_valid_state(c.hvac) && c.hvac != "off";
  std::string st = !is_valid_state(c.hvac) ? "Unavailable" : (on ? capitalize(c.hvac == "fan_only" ? "fan" : c.hvac) : "Off");
  set_text(c.status, st);
  lv_obj_set_style_text_color(c.target_lbl, lv_color_hex(on ? C_BLUE : C_TEXT), 0);
  set_text(c.target_lbl, std::isnan(c.target) ? "--" : num(c.target, fmodf(c.target, 1) != 0 ? 1 : 0, "°"));
  float room = !std::isnan(c.room) ? c.room : c.current;
  std::string range = num(c.min_t, 0, "") + "-" + num(c.max_t, 0, "°");
  set_text(c.room_lbl, std::isnan(room) ? range : "Room " + num(room, 0, "°") + "   (" + range + ")");
  lv_obj_set_style_bg_color(c.power, lv_color_hex(on ? C_BLUE : C_TILE), 0);
  lv_obj_set_style_text_color(c.power, lv_color_hex(on ? C_BLUE_TEXT : C_TEXT), 0);
  set_text(c.power_lbl, on ? "On" : "Off");
  for (int k = 0; k < 4; k++) {
    bool sel = on && c.hvac == HVAC_MODES[k];
    lv_obj_set_style_bg_color(c.mode[k], lv_color_hex(sel ? C_BLUE : C_TILE), 0);
    lv_obj_set_style_text_color(c.mode_lbl[k], lv_color_hex(sel ? C_BLUE_TEXT : 0xC9D1DA), 0);
    bool fsel = c.fan == FAN_MODES[k];
    lv_obj_set_style_bg_color(c.fan_btn[k], lv_color_hex(fsel ? C_BLUE : C_TILE), 0);
    lv_obj_set_style_text_color(c.fan_lbl[k], lv_color_hex(fsel ? C_BLUE_TEXT : 0xC9D1DA), 0);
  }
}

inline void render_bed(int i) {
  Bed &b = bed[i];
  if (b.bar == nullptr) return;
  set_text(b.title, b.name);
  uint32_t rgb = ((uint32_t) b.r << 16) | ((uint32_t) b.g << 8) | (uint32_t) b.b;
  int pct = std::isnan(b.brightness) ? 0 : (int) lroundf(b.brightness * 100.0f / 255.0f);
  if (!b.on) pct = 0;
  lv_bar_set_value(b.bar, pct, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(b.bar, lv_color_hex(b.on ? rgb : C_DIM), LV_PART_INDICATOR);
  set_text(b.pct_lbl, b.on ? fmt("%d%%", pct) : "Off");
  lv_obj_set_style_bg_color(b.power, lv_color_hex(b.on ? rgb : C_TILE), 0);
  // dark text on light colours, light text on dark ones
  int lum = (b.r * 299 + b.g * 587 + b.b * 114) / 1000;
  lv_obj_set_style_text_color(b.power, lv_color_hex(b.on && lum > 120 ? 0x1A1200 : C_TEXT), 0);
  set_text(b.power_lbl, b.on ? "On" : "Off");
  // ring around the swatch closest to the current colour
  int best = -1;
  long best_d = 1L << 30;
  for (int k = 0; k < 8; k++) {
    int cr = (b.colors[k] >> 16) & 0xFF, cg = (b.colors[k] >> 8) & 0xFF, cb = b.colors[k] & 0xFF;
    long d = (long) (cr - b.r) * (cr - b.r) + (long) (cg - b.g) * (cg - b.g) + (long) (cb - b.b) * (cb - b.b);
    if (d < best_d) best_d = d, best = k;
  }
  for (int k = 0; k < 8; k++) {
    bool sel = b.on && k == best && best_d < 6000;
    lv_obj_set_style_outline_width(b.swatch[k], sel ? 3 : 0, 0);
    lv_obj_set_style_text_color(b.swatch_lbl[k], lv_color_hex(sel ? C_TEXT : C_MUTED), 0);
  }
}

inline const char *compass(float deg) {
  static const char *const D[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  if (std::isnan(deg)) return "";
  int i = (int) lroundf(fmodf(deg + 360.0f, 360.0f) / 45.0f) % 8;
  return D[i];
}

inline void render_weather() {
  const char *ic = weather_icon(wx.cond);
  std::string t = num(wx.temp, 0, "°");
  std::string c = weather_text(wx.cond);
  std::string hl, sub;
  if (!wx.days.empty()) hl = fmt("H %d°  L %d°", wx.days[0].hi, wx.days[0].lo);
  sub = hl + (std::isnan(wx.humidity) ? "" : (hl.empty() ? "" : "  ") + num(wx.humidity, 0, "%"));
  // home
  set_text(home_ui.w_icon, ic);
  set_text(home_ui.w_temp, t);
  set_text(home_ui.w_cond, c);
  set_text(home_ui.w_sub, sub);
  // screensaver
  set_text(saver_ui.w_icon, ic);
  set_text(saver_ui.w_temp, t);
  set_text(saver_ui.w_cond, c);
  set_text(saver_ui.w_sub, sub);
  // weather page
  set_text(wx_ui.icon, ic);
  set_text(wx_ui.temp, t);
  set_text(wx_ui.cond, c);
  set_text(wx_ui.stat[0], num(wx.humidity, 0, "%"));
  set_text(wx_ui.stat[1], std::isnan(wx.wind) ? "--" : num(wx.wind, 0, "") + " " + wx.wind_unit + " " + compass(wx.bearing));
  set_text(wx_ui.stat[2], num(wx.uv, 1));
  set_text(wx_ui.stat[3], num(wx.pressure, 0));
  show(radar_ui.btn, radar.used);
  for (int i = 0; i < 5; i++) {
    bool has = i < (int) wx.days.size();
    show(wx_ui.f_day[i], has);
    show(wx_ui.f_icon[i], has);
    show(wx_ui.f_rain[i], has);
    show(wx_ui.f_lo[i], has);
    show(wx_ui.f_hi[i], has);
    if (!has) continue;
    auto &d = wx.days[i];
    set_text(wx_ui.f_day[i], i == 0 ? "Today" : d.day);
    set_text(wx_ui.f_icon[i], weather_icon(d.cond));
    set_text(wx_ui.f_rain[i], fmt("%.1f mm", d.mm));
    set_text(wx_ui.f_lo[i], fmt("%d°", d.lo));
    set_text(wx_ui.f_hi[i], fmt("%d°", d.hi));
  }
}

inline std::string day_label(const std::string &iso) {
  // iso: YYYY-MM-DD -> "TUE 15"
  int y, m, d;
  if (sscanf(iso.c_str(), "%d-%d-%d", &y, &m, &d) != 3) return iso;
  static const char *const W[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
  // Sakamoto's day-of-week
  static const int T[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  int yy = m < 3 ? y - 1 : y;
  int w = (yy + yy / 4 - yy / 100 + yy / 400 + T[m - 1] + d) % 7;
  return fmt("%s %d", W[w], d);
}

inline void render_calendar() {
  std::string today = today_iso();
  std::string now = time_hm();
  // ----- home card: the event happening now, else the next one
  const CalEvent *next = nullptr;
  bool is_now = false;
  for (auto &e : events) {
    if (e.all_day) continue;
    if (e.date == today && !e.end.empty() && e.end <= now) continue;
    next = &e;
    is_now = e.date == today && e.start <= now;
    break;
  }
  if (next == nullptr)
    for (auto &e : events)
      if (e.all_day && e.date == today) {
        next = &e;
        break;
      }
  if (next == nullptr && !events.empty()) next = &events[0];
  show(home_ui.ev_card, next != nullptr);
  if (next != nullptr) {
    std::string when;
    if (next->all_day)
      when = next->date == today ? "Today • All day" : day_label(next->date) + " • All day";
    else if (is_now)
      when = "Now • until " + next->end;
    else if (next->date == today)
      when = "Today • " + next->start;
    else
      when = day_label(next->date) + " • " + next->start;
    set_text(home_ui.ev_time, when);
    set_text(home_ui.ev_title, next->title);
  }
  // ----- calendar page: today's first two events as cards; the rest of today and the
  // next days in the list on the right
  set_text(cal_ui.today_hdr, "TODAY • " + day_label(today));
  int card = 0;
  std::vector<const CalEvent *> listed;
  for (auto &e : events) {
    if (e.date < today) continue;
    if (e.date == today) {
      if (!e.all_day && !e.end.empty() && e.end <= now) continue;  // already over
      if (card < 2) {
        show(cal_ui.card[card], true);
        set_text(cal_ui.card_time[card], e.all_day ? "All day" : e.start + " - " + e.end);
        set_text(cal_ui.card_title[card], e.title);
        card++;
        continue;
      }
    }
    listed.push_back(&e);
  }
  show(cal_ui.empty, card == 0);
  for (int k = card; k < 2; k++) show(cal_ui.card[k], false);
  int row = 0;
  std::string last_day;
  for (const CalEvent *ep : listed) {
    const CalEvent &e = *ep;
    if (row >= 9) break;
    if (e.date != last_day) {
      if (row >= 8) break;  // no room for a header plus a row
      last_day = e.date;
      show(cal_ui.row_time[row], true);
      show(cal_ui.row_text[row], false);
      lv_obj_set_style_text_color(cal_ui.row_time[row], lv_color_hex(e.date == today ? C_AMBER : C_MUTED), 0);
      lv_obj_set_width(cal_ui.row_time[row], 200);
      set_text(cal_ui.row_time[row], e.date == today ? "LATER TODAY" : day_label(e.date));
      row++;
    }
    show(cal_ui.row_time[row], true);
    show(cal_ui.row_text[row], true);
    lv_obj_set_style_text_color(cal_ui.row_time[row], lv_color_hex(C_SKY), 0);
    lv_obj_set_width(cal_ui.row_time[row], 56);
    set_text(cal_ui.row_time[row], e.all_day ? "All day" : e.start);
    set_text(cal_ui.row_text[row], e.title);
    row++;
  }
  for (int k = row; k < 9; k++) {
    show(cal_ui.row_time[k], false);
    show(cal_ui.row_text[k], false);
  }
}

inline void render_status_icons();
inline void render_energy() {
  auto kw = [](float w) { return std::isnan(w) ? NAN : w * energy.power_scale; };
  float solar = kw(energy.value[E_SOLAR]), home = kw(energy.value[E_HOME]), grid = kw(energy.value[E_GRID]);
  float batt = kw(energy.value[E_BATT]);
  set_text(en_ui.val[0], num(solar, 1));
  set_text(en_ui.val[1], num(home, 1));
  set_text(en_ui.val[2], num(energy.value[E_SOC], 0, "%"));
  set_text(en_ui.val[3], num(std::isnan(grid) ? NAN : fabsf(grid), 1));
  set_text(en_ui.sub[0], "kW now");
  set_text(en_ui.sub[1], "kW load");
  std::string bs;
  if (std::isnan(batt) || fabsf(batt) < 0.05f)
    bs = "idle";
  else {
    bool charging = energy.battery_charge_negative ? batt < 0 : batt > 0;
    bs = (charging ? "+" : "-") + num(fabsf(batt), 1, charging ? " kW in" : " kW out");
  }
  set_text(en_ui.sub[2], bs);
  set_text(en_ui.sub[3], std::isnan(grid) ? "kW" : (grid >= 0 ? "kW in" : "kW out"));
  float bars[3] = {energy.value[E_USED], energy.value[E_SOLAR_DAY], energy.value[E_BOUGHT]};
  float mx = 1;
  for (float v : bars)
    if (!std::isnan(v) && v > mx) mx = v;
  for (int i = 0; i < 3; i++) {
    lv_bar_set_value(en_ui.bar[i], std::isnan(bars[i]) ? 0 : (int) (bars[i] * 100 / (mx * 1.05f)), LV_ANIM_OFF);
    set_text(en_ui.bar_val[i], num(bars[i], 1, " kWh"));
  }
  float y = energy.value[E_USED_YDAY];
  set_text(en_ui.yday, std::isnan(y) ? "" : "Yesterday " + num(y, 1, " kWh used"));
  render_status_icons();
}

// ---- weather station
inline const char *uv_level(float uv) {
  if (std::isnan(uv)) return "";
  if (uv < 3) return "Low";
  if (uv < 6) return "Moderate";
  if (uv < 8) return "High";
  if (uv < 11) return "Very high";
  return "Extreme";
}

inline void render_station() {
  if (!station.used || st_ui.temp == nullptr) return;
  auto v = [](int k) { return to_f(station.value[k]); };
  set_text(st_ui.title, station.name);
  float b = v(S_BATT);
  set_text(st_ui.batt, std::isnan(b) ? "" : "Battery " + num(b, 0, "%"));
  set_text(st_ui.temp, num(v(S_TEMP), 1, "°"));
  float fl = v(S_FEELS);
  set_text(st_ui.feels, std::isnan(fl) ? "" : "Feels like " + num(fl, 0, "°"));
  set_text(st_ui.hum, num(v(S_HUM), 0, "%"));
  float dp = v(S_DEW);
  set_text(st_ui.dew, std::isnan(dp) ? "" : "Dew point " + num(dp, 0, "°"));
  set_text(st_ui.speed, num(v(S_WIND), 1));
  set_text(st_ui.unit, station.wind_unit);
  float deg = v(S_DIR);
  std::string card = is_valid_state(station.value[S_CARD]) ? station.value[S_CARD] : compass(deg);
  set_text(st_ui.dir, card.empty() ? "--" : card);
  set_text(st_ui.deg, std::isnan(deg) ? "" : num(deg, 0, "°"));
  set_text(st_ui.gust, num(v(S_GUST), 1, (" " + station.wind_unit).c_str()));
  // dot on the ring at the direction the wind comes from (0 = north = top)
  show(st_ui.dot, !std::isnan(deg));
  if (!std::isnan(deg)) {
    float a = deg * (float) M_PI / 180.0f;
    const int r = 39, cx = 8 + 42, cy = 24 + 42;  // middle of the ring's stroke; ring centre in the card
    lv_obj_set_pos(st_ui.dot, cx + (int) lroundf(r * sinf(a)) - 6, cy - (int) lroundf(r * cosf(a)) - 6);
  }
  set_text(st_ui.val[0], num(v(S_RAIN), 1, (" " + station.rain_unit).c_str()));
  float rr = v(S_RATE);
  set_text(st_ui.sub[0], std::isnan(rr) ? "" : "Now " + num(rr, rr < 10 && rr != 0 ? 1 : 0, (" " + station.rain_unit + "/h").c_str()));
  set_text(st_ui.val[1], num(v(S_PRESS), 0));
  set_text(st_ui.sub[1], station.pressure_unit);
  float uv = v(S_UV);
  set_text(st_ui.val[2], num(uv, 0));
  set_text(st_ui.sub[2], uv_level(uv));
  set_text(st_ui.val[3], num(v(S_HEAT), 0, "°"));
}

// ---- security and the status icons
inline int sec_open_count() {
  int n = 0;
  for (int i = 0; i < sec.n_sensors; i++) n += sensor_open(sec.sensors[i]) ? 1 : 0;
  return n;
}

// Which source supplies most of the house right now: 0 solar, 1 battery, 2 grid, -1 unknown.
inline int power_source() {
  if (!energy.used) return -1;
  float solar = energy.value[E_SOLAR], batt = energy.value[E_BATT], grid = energy.value[E_GRID];
  float from_batt = std::isnan(batt) ? NAN : (energy.battery_charge_negative ? batt : -batt);  // discharge > 0
  float vals[3] = {solar, from_batt, grid};
  int best = -1;
  float bv = 0;
  for (int k = 0; k < 3; k++)
    if (!std::isnan(vals[k]) && vals[k] > bv) bv = vals[k], best = k;
  return best;
}

inline void set_icon(lv_obj_t *l, const char *glyph, uint32_t color) {
  if (l == nullptr) return;
  set_text(l, glyph);
  lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
}

inline void render_status_icons() {
  const std::string &st = sec_shown();
  bool lock_known = sec.used && !sec.entity.empty() && is_valid_state(st);
  bool home = sec_is_home(st);
  const char *lock_g = home ? icon("shield-lock-open") : icon("shield-lock");
  uint32_t lock_c = home ? C_OK : C_ALERT;
  int ps = power_source();
  static const char *const PS_ICON[3] = {"\U000F0599", "\U000F0079", "\U000F0D3E"};  // sun, battery, pylon
  static const uint32_t PS_COLOR[3] = {C_AMBER, C_OK, C_ALERT};
  bool open = sec_open_count() > 0;
  lv_obj_t *locks[2] = {home_ui.st_lock, saver_ui.st_lock};
  lv_obj_t *pows[2] = {home_ui.st_power, saver_ui.st_power};
  lv_obj_t *doors[2] = {home_ui.st_door, saver_ui.st_door};
  // smoke or water leak right now (also after the alarm screen was dismissed)
  bool smoke = false, leak = false;
  for (int i = 0; i < safety.n; i++)
    if (safe_alarm(safety.sensors[i])) (safety.sensors[i].kind == SK_LEAK ? leak : smoke) = true;
  lv_obj_t *safes[2] = {home_ui.st_safety, saver_ui.st_safety};
  for (int k = 0; k < 2; k++) {
    show(locks[k], lock_known);
    if (lock_known) set_icon(locks[k], lock_g, lock_c);
    show(pows[k], ps >= 0);
    if (ps >= 0) set_icon(pows[k], PS_ICON[ps], PS_COLOR[ps]);
    show(doors[k], open);
    show(safes[k], smoke || leak);
    if (smoke || leak) set_icon(safes[k], smoke ? icon("smoke-detector-variant-alert") : G_WATER_ALERT, C_ALERT);
  }
  // Home's column holds 3 icons comfortably; with 4 it packs them closer
  if (home_ui.st_col != nullptr)
    lv_obj_set_style_pad_row(home_ui.st_col, (lock_known + (ps >= 0) + open + (smoke || leak)) > 3 ? 2 : 6, 0);
}

// ---- safety: smoke and water leak sensors
inline void render_alert();
inline void render_safety() {
  render_status_icons();
  render_alert();
  if (safe_ui.state == nullptr) return;
  int smoke = 0, leak = 0, alarms = 0, offline = 0;
  for (int i = 0; i < safety.n; i++) {
    const SafeSensor &x = safety.sensors[i];
    (x.kind == SK_LEAK ? leak : smoke)++;
    if (safe_alarm(x)) alarms++;
    else if (!is_valid_state(x.state)) offline++;
  }
  bool smoke_on = false, leak_on = false;
  for (int i = 0; i < safety.n; i++)
    if (safe_alarm(safety.sensors[i])) (safety.sensors[i].kind == SK_LEAK ? leak_on : smoke_on) = true;
  uint32_t c = alarms > 0 ? C_ALERT : safety.n == 0 ? C_MUTED : C_OK;
  lv_obj_set_style_bg_color(safe_ui.circle, lv_color_hex(c), 0);
  set_icon(safe_ui.icon, alarms == 0 ? G_SHIELD_CHECK : smoke_on ? icon("smoke-detector-variant-alert") : G_WATER_ALERT, c);
  std::string st = alarms == 0 ? "All clear" : smoke_on && leak_on ? "Alarm" : smoke_on ? "Smoke!" : "Leak!";
  set_text(safe_ui.state, st);
  lv_obj_set_style_text_color(safe_ui.state, lv_color_hex(c), 0);
  set_text(safe_ui.sub, alarms == 0 ? (safety.n == 0 ? std::string("No sensors in the config") : std::string("No smoke, no leaks"))
                        : smoke_on && leak_on ? std::string("Smoke and water leak") : smoke_on ? std::string("Smoke detected") : std::string("Water leak detected"));
  set_text(safe_ui.count, fmt("%d smoke  •  %d leak", smoke, leak));
  // the list: alarms first, then sensors with no signal, then the rest
  int shown = 0;
  int total_rows = safety.n > SAFE_ROWS ? SAFE_ROWS - 1 : SAFE_ROWS;
  for (int pass = 0; pass < 3; pass++)
    for (int i = 0; i < safety.n && shown < total_rows; i++) {
      const SafeSensor &x = safety.sensors[i];
      bool al = safe_alarm(x), off = !al && !is_valid_state(x.state);
      if ((pass == 0) != al || (pass == 1) != off) continue;
      bool lk = x.kind == SK_LEAK;
      set_icon(safe_ui.row_icon[shown], al ? (lk ? G_WATER_ALERT : icon("smoke-detector-variant-alert"))
                                           : (lk ? icon("water-percent") : icon("smoke-detector-variant")),
               al ? C_ALERT : off ? C_DIM : C_MUTED);
      set_text(safe_ui.row_name[shown], safe_name(x));
      set_text(safe_ui.row_state[shown], al ? (lk ? "LEAK" : "SMOKE") : off ? "No signal" : "OK");
      lv_obj_set_style_text_color(safe_ui.row_state[shown], lv_color_hex(al ? C_ALERT : off ? C_MUTED : C_OK), 0);
      lv_obj_set_style_bg_opa(safe_ui.row[shown], al ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
      show(safe_ui.row[shown], true);
      shown++;
    }
  if (safety.n > SAFE_ROWS) {  // last row: "+N more"
    int more = safety.n - shown;
    set_icon(safe_ui.row_icon[shown], icon("smoke-detector-variant"), C_MUTED);
    set_text(safe_ui.row_name[shown], fmt("+%d more", more));
    set_text(safe_ui.row_state[shown], "");
    lv_obj_set_style_bg_opa(safe_ui.row[shown], LV_OPA_TRANSP, 0);
    show(safe_ui.row[shown], true);
    shown++;
  }
  for (int r = shown; r < SAFE_ROWS; r++) show(safe_ui.row[r], false);
  set_text(safe_ui.footer, offline > 0 ? fmt("%d with no signal", offline) : std::string());
}

// The red alarm screen: shown over any page while a smoke or leak sensor is alarming and
// its alarm wasn't dismissed with the X. A new alarm (or the same sensor alarming again
// after it cleared) brings it back.
inline void render_alert() {
  if (alert_ui.root == nullptr) return;
  bool smoke = false, leak = false;
  std::vector<const SafeSensor *> act;
  for (int i = 0; i < safety.n; i++) {
    const SafeSensor &x = safety.sensors[i];
    if (!safe_alarm(x) || x.dismissed) continue;
    act.push_back(&x);
    (x.kind == SK_LEAK ? leak : smoke) = true;
  }
  if (act.empty()) {
    if (alert_shown) lv_anim_delete(alert_ui.icon, nullptr);
    show(alert_ui.root, false);
    alert_shown = false;
    return;
  }
  set_text(alert_ui.icon, smoke ? icon("smoke-detector-variant-alert") : G_WATER_ALERT);
  set_text(alert_ui.title, smoke && leak ? "SMOKE AND WATER LEAK" : smoke ? "SMOKE DETECTED" : "WATER LEAK DETECTED");
  std::string names, since;
  for (size_t k = 0; k < act.size() && k < 3; k++) names += (k ? "\n" : "") + safe_name(*act[k]);
  if (act.size() > 3) names += fmt("\n+%d more", (int) act.size() - 3);
  for (auto *x : act)
    if (!x->since.empty() && (since.empty() || x->since < since)) since = x->since;
  set_text(alert_ui.names, names);
  set_text(alert_ui.since, since.empty() ? std::string() : "Since " + since);
  if (!alert_shown) {
    alert_shown = true;
    lv_obj_move_foreground(alert_ui.root);
    show(alert_ui.root, true);
    if (hooks.set_backlight) hooks.set_backlight(brightness_day);  // wake the screen
    lv_anim_t a;  // the icon pulses
    lv_anim_init(&a);
    lv_anim_set_var(&a, alert_ui.icon);
    lv_anim_set_values(&a, LV_OPA_40, LV_OPA_COVER);
    lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_style_opa((lv_obj_t *) o, (lv_opa_t) v, 0); });
    lv_anim_set_duration(&a, 500);
    lv_anim_set_reverse_duration(&a, 500);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_start(&a);
  }
}

// Room sensors next to the weather on the screensaver.
inline void render_room() {
  bool t = !room.temp_entity.empty(), h = !room.hum_entity.empty();
  show(saver_ui.room_sep, t || h);
  show(saver_ui.room_t_icon, t);
  show(saver_ui.room_t, t);
  show(saver_ui.room_h_icon, h);
  show(saver_ui.room_h, h);
  set_text(saver_ui.room_t, num(room.temp, 1, "°"));
  set_text(saver_ui.room_h, num(room.hum, 0, "%"));
}

inline void render_security() {
  render_status_icons();
  if (sec_ui.state == nullptr) return;
  const std::string &st = sec_shown();
  bool known = is_valid_state(st);
  bool home = sec_is_home(st);
  uint32_t c = !known ? C_MUTED : home ? C_OK : C_ALERT;
  lv_obj_set_style_bg_color(sec_ui.circle, lv_color_hex(c), 0);
  set_icon(sec_ui.icon, home || !known ? icon("shield-lock-open") : icon("shield-lock"), c);
  set_text(sec_ui.state, known ? st : "--");
  lv_obj_set_style_text_font(sec_ui.state, st.size() <= 8 ? fonts.f28 : fonts.f20, 0);  // "Armed Home" needs the smaller size
  lv_obj_set_y(sec_ui.state, st.size() <= 8 ? 92 : 98);
  lv_obj_set_style_text_color(sec_ui.state, lv_color_hex(c), 0);
  set_text(sec_ui.sub, !known ? "No status" : home ? "Alarm off" : "Alarm on");
  // the button switches between the two options
  bool to_arm = home || !known;
  set_text(sec_ui.btn_lbl, to_arm ? ("Arm " + (sec.arm_option.rfind("Armed ", 0) == 0 ? sec.arm_option.substr(6) : sec.arm_option)) : std::string("Disarm"));
  set_text(sec_ui.btn_icon, to_arm ? icon("shield-lock") : icon("shield-lock-open"));
  lv_obj_set_style_bg_color(sec_ui.btn, lv_color_hex(to_arm ? C_ALERT_BG : 0x2E8B57), 0);
  // open doors and windows (sensors with no signal are left out)
  int open = sec_open_count(), closed = 0;
  for (int i = 0; i < sec.n_sensors; i++)
    if (!sensor_open(sec.sensors[i]) && is_valid_state(sec.sensors[i].state)) closed++;
  show(sec_ui.badge, open > 0);
  set_text(sec_ui.badge_lbl, fmt("%d open", open));
  int shown = 0, rows = open > SEC_ROWS ? SEC_ROWS - 1 : SEC_ROWS;
  for (int i = 0; i < sec.n_sensors && shown < rows; i++) {
    const SecSensor &x = sec.sensors[i];
    if (!sensor_open(x)) continue;
    std::string nm = !x.name.empty() ? x.name : !x.ha_name.empty() ? x.ha_name : x.entity;
    bool win = x.entity.find("window") != std::string::npos || nm.find("indow") != std::string::npos;
    set_text(sec_ui.row_icon[shown], win ? icon("window-open-variant") : icon("door-open"));
    set_text(sec_ui.row_name[shown], nm);
    set_text(sec_ui.row_state[shown], "Open");
    show(sec_ui.row[shown], true);
    shown++;
  }
  if (open > SEC_ROWS) {  // last row: "+N more"
    set_text(sec_ui.row_icon[shown], icon("door-open"));
    set_text(sec_ui.row_name[shown], fmt("+%d more", open - shown));
    set_text(sec_ui.row_state[shown], "Open");
    show(sec_ui.row[shown], true);
    shown++;
  }
  for (int r = shown; r < SEC_ROWS; r++) show(sec_ui.row[r], false);
  show(sec_ui.empty, open == 0);
  if (sec.n_sensors == 0) set_text(sec_ui.empty, "No sensors in the config");
  set_text(sec_ui.footer, sec.n_sensors == 0 ? std::string() : open == 0 ? fmt("All %d closed", closed) : fmt("%d other%s closed", closed, closed == 1 ? "" : "s"));
}

inline void render_camera() {
  int n = cams[1].used ? 2 : 1;
  show(cam_ui.sel_box, n > 1);
  for (int k = 0; k < 2; k++) {
    bool sel = k == cam_selected;
    set_text(cam_ui.sel_lbl[k], cams[k].name);
    lv_obj_set_style_bg_color(cam_ui.sel[k], lv_color_hex(sel ? C_TEXT : C_BG), 0);
    lv_obj_set_style_bg_opa(cam_ui.sel[k], sel ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_text_color(cam_ui.sel_lbl[k], lv_color_hex(sel ? C_BG : C_TEXT), 0);
    CamBtn &b = cam_btns[k];
    show(cam_ui.btn[k], b.used);
    if (!b.used) continue;
    bool on = b.state == "on";
    set_text(cam_ui.btn_lbl[k], b.name);
    set_text(cam_ui.btn_icon[k], icon(b.icon_name, default_icon_for(b.entity)));
    lv_obj_set_style_bg_color(cam_ui.btn[k], lv_color_hex(on ? C_AMBER : C_BG), 0);
    lv_obj_set_style_bg_opa(cam_ui.btn[k], on ? LV_OPA_COVER : LV_OPA_80, 0);
    lv_obj_set_style_text_color(cam_ui.btn[k], lv_color_hex(on ? C_ON_TEXT : (domain_of(b.entity) == "siren" ? C_RED : C_TEXT)), 0);
  }
  if (cam_ui.play != nullptr) {
    show(cam_ui.play, !cam_playing);
    if (!cam_playing) show(cam_ui.msg, false);
    set_text(cam_ui.ctl_icon, icon(cam_playing ? "stop" : "play"));
  }
}

inline void cam_play(bool on) {
  cam_playing = on;
  if (!on && hooks.stop_camera) hooks.stop_camera();
  cam_last_fetch = 0;
  if (on) {
    show(cam_ui.img, false);  // hide the old frame until the new one arrives
    set_text(cam_ui.msg, "Loading camera...");
    show(cam_ui.msg, true);
  }
  render_camera();
  if (on) show(cam_ui.msg, true);
}

// Screensaver greeting: morning 5-10, evening 17-20, night 20-02, "Hi" otherwise.
inline std::string greeting_for(int hour) {
  if (greeting_name.empty()) return "";
  const char *g = nullptr;
  if (hour >= 5 && hour < 10) g = "Good morning";
  else if (hour >= 17 && hour < 20) g = "Good evening";
  else if (hour >= 20 || hour < 2) g = "Good night";
  return std::string(g == nullptr ? "Hi" : g) + ", " + greeting_name;
}

inline void render_clock() {
  if (clock_src == nullptr) return;
  auto t = clock_src->now();
  if (!t.is_valid()) return;
  std::string hm = t.strftime("%H:%M");
  if (hm[0] == '0') hm.erase(0, 1);  // 6:58, not 06:58
  for (auto *c : slide_clocks) set_clock(c, hm);
  // Home: "Wednesday, 16 Dec" when it fits next to the status icons, else "Wed, 16 Dec"
  std::string d = t.strftime("%A, %d %b");
  if (text_width(fonts.f20, d) > 186) d = t.strftime("%a, %d %b");
  set_text(home_ui.date, d);
  set_text(saver_ui.date, t.strftime("%A, %d %B"));
  set_text(saver_ui.greeting, greeting_for(t.hour));
}

inline void render_all() {
  for (int g = 0; g < TILE_GROUPS; g++)
    for (int i = 0; i < TILE_COUNT[g]; i++) render_tile(g, i);
  render_lights_header(0);
  render_lights_header(1);
  render_climate(0);
  render_climate(1);
  render_bed(0);
  render_bed(1);
  render_weather();
  render_calendar();
  render_energy();
  render_station();
  render_security();
  render_safety();
  render_room();
  render_camera();
  render_clock();
  render_dots();
}

// ------------------------------------------------------------------ actions
inline uint32_t now_ms() { return millis(); }

inline void call_entity(const std::string &action, const std::string &entity) {
  if (hooks.entity_action && !entity.empty()) hooks.entity_action(action, entity);
}

inline std::string toggle_action(const std::string &entity) {
  std::string d = domain_of(entity);
  if (d == "scene" || d == "script") return d + ".turn_on";
  if (d == "button" || d == "input_button") return d + ".press";
  return "homeassistant.toggle";
}

inline void bed_apply_color(Bed &b, uint32_t rgb, int pct) {
  b.r = (rgb >> 16) & 0xFF, b.g = (rgb >> 8) & 0xFF, b.b = rgb & 0xFF;
  b.on = true;
  b.brightness = pct * 255.0f / 100.0f;
  b.pending_until = now_ms() + 2500;
  if (hooks.light_color) hooks.light_color(b.entity, b.r, b.g, b.b, pct);
}

// ------------------------------------------------------------------ rain radar panel
inline std::string radar_map_url() {
  if (radar.map.empty() || radar.map.rfind("http", 0) == 0) return radar.map;
  return ha_url + radar.map;
}

inline void radar_fetch(uint32_t now) {
  radar.last_fetch = now == 0 ? 1 : now;
  radar.error_shown = false;
  if (hooks.fetch_radar) hooks.fetch_radar(radar_map_url(), radar.lat, radar.lon);
}

inline void radar_open() {
  if (!radar.used || radar_ui.root == nullptr) return;
  radar_shown = true;
  uint32_t now = now_ms();
  if (radar.shown_at == 0 || now - radar.shown_at >= radar.refresh_ms) {
    if (radar.shown_at == 0) {  // nothing to show yet; an older picture stays up while it reloads
      set_text(radar_ui.msg, "Loading radar...");
      show(radar_ui.msg, true);
    }
    radar_fetch(now);
  }
  lv_obj_move_foreground(radar_ui.root);
  show(radar_ui.root, true);
  render_dots();
}

inline void radar_close() {
  radar_shown = false;
  show(radar_ui.root, false);
  render_dots();
}

// A finished picture from radarfeed. when = the radar frame's time (unix seconds).
inline void on_radar_image(const lv_image_dsc_t *dsc, uint32_t when) {
  if (radar_ui.img == nullptr || dsc == nullptr) return;
  lv_image_set_src(radar_ui.img, (const void *) nullptr);  // force LVGL to re-read the pixels
  lv_image_set_src(radar_ui.img, (const void *) dsc);
  lv_obj_invalidate(radar_ui.img);
  show(radar_ui.img, true);
  show(radar_ui.marker, true);
  show(radar_ui.msg, false);
  radar.shown_at = now_ms();
  if (radar.shown_at == 0) radar.shown_at = 1;
  std::string t;
  if (when != 0) {
    time_t tt = (time_t) when;
    struct tm lt;
    localtime_r(&tt, &lt);
    char b[8];
    strftime(b, sizeof(b), "%H:%M", &lt);
    t = b;
  }
  radar.time_text = t;
  radar.error_shown = false;
  lv_obj_set_style_text_color(radar_ui.time, lv_color_hex(C_MUTED), 0);
  set_text(radar_ui.time, t);
}

// The last fetch failed (radarfeed keeps saying so until the next one starts).
inline void on_radar_error() {
  if (!radar_shown || radar.error_shown) return;
  radar.error_shown = true;
  // try again in a minute rather than after the full refresh time
  if (radar.refresh_ms > 60000) radar.last_fetch = now_ms() - (radar.refresh_ms - 60000);
  if (radar.shown_at != 0) {  // keep showing the last good picture, but say it is old
    lv_obj_set_style_text_color(radar_ui.time, lv_color_hex(C_AMBER), 0);
    set_text(radar_ui.time, radar.time_text.empty() ? "not updated" : radar.time_text + ", not updated");
    return;
  }
  set_text(radar_ui.msg, "Radar not available");
  show(radar_ui.msg, true);
}

inline void on_event(lv_event_t *e) {
  Tag *t = static_cast<Tag *>(lv_event_get_user_data(e));
  if (t == nullptr) return;
  lv_obj_t *target = (lv_obj_t *) lv_event_get_current_target(e);
  switch (t->kind) {
    case K_TILE: {
      Tile &tile = tiles[t->a][t->b];
      if (!tile.used) return;
      std::string d = domain_of(tile.entity);
      bool on = is_on_state(tile.state);
      if (d == "climate")
        call_entity(on ? "climate.turn_off" : "climate.turn_on", tile.entity);
      else
        call_entity(toggle_action(tile.entity), tile.entity);
      // things that stay on/off: show the new state now (scenes, scripts, buttons don't)
      static const char *const TOGGLES[] = {"light", "switch", "fan", "input_boolean", "climate", "siren", "humidifier"};
      Opt *opt = nullptr;
      for (auto *tg : TOGGLES)
        if (d == tg && is_valid_state(tile.state)) opt = &tile.opt;
      set_busy(target, tile.entity, opt ? std::function<bool()>([opt]() { return opt->until == 0; }) : nullptr);
      for (auto *tg : TOGGLES)
        if (d == tg && is_valid_state(tile.state)) {
          opt_set(tile.state, tile.opt, on ? "off" : "on", now_ms());
          render_tile(t->a, t->b);
          if (t->a > 0) render_lights_header(t->a - 1);
        }
      break;
    }
    case K_CLIM_POWER: {
      Climate &c = clim[t->a];
      bool on = is_valid_state(c.hvac) && c.hvac != "off";
      call_entity(on ? "climate.turn_off" : "climate.turn_on", c.entity);
      set_busy(target, c.entity, [&c]() { return c.hvac_opt.until == 0; });
      if (is_valid_state(c.hvac)) {
        opt_set(c.hvac, c.hvac_opt, on ? "off" : c.last_mode, now_ms());
        render_climate(t->a);
      }
      break;
    }
    case K_CLIM_MODE: {
      Climate &c = clim[t->a];
      c.hvac = HVAC_MODES[t->b];
      render_climate(t->a);
      if (hooks.set_hvac_mode) hooks.set_hvac_mode(c.entity, HVAC_MODES[t->b]);
      set_busy(target, c.entity);
      break;
    }
    case K_CLIM_FAN: {
      Climate &c = clim[t->a];
      c.fan = FAN_MODES[t->b];
      render_climate(t->a);
      if (hooks.set_fan_mode) hooks.set_fan_mode(c.entity, FAN_MODES[t->b]);
      set_busy(target, c.entity);
      break;
    }
    case K_CLIM_STEP: {
      Climate &c = clim[t->a];
      if (std::isnan(c.target)) return;
      c.target = std::min(c.max_t, std::max(c.min_t, c.target + t->b * c.step));
      c.pending_until = now_ms() + 3000;
      render_climate(t->a);
      if (hooks.set_temperature) hooks.set_temperature(c.entity, c.target);
      set_busy(target, c.entity);
      break;
    }
    case K_BED_SWATCH: {
      Bed &b = bed[t->a];
      int pct = (b.on && !std::isnan(b.brightness)) ? (int) lroundf(b.brightness * 100 / 255.0f) : 60;
      bed_apply_color(b, b.colors[t->b], pct < 1 ? 1 : pct);
      set_busy(target, b.entity);
      render_bed(t->a);
      break;
    }
    case K_BED_STEP: {  // -/+ 10% (the low end goes 10 -> 5 -> 1)
      Bed &b = bed[t->a];
      int pct = (b.on && !std::isnan(b.brightness)) ? (int) lroundf(b.brightness * 100 / 255.0f) : 0;
      if (t->b > 0) pct = pct < 5 ? 5 : (pct < 10 ? 10 : std::min(100, (pct / 10 + 1) * 10));
      else if (pct > 10) pct = ((pct + 9) / 10 - 1) * 10;
      else pct = pct > 5 ? 5 : 1;
      b.on = true;
      b.brightness = pct * 255.0f / 100.0f;
      b.pending_until = now_ms() + 2500;
      render_bed(t->a);
      if (hooks.light_brightness) hooks.light_brightness(b.entity, pct);
      set_busy(target, b.entity);
      break;
    }
    case K_BED_POWER: {
      Bed &b = bed[t->a];
      call_entity(b.on ? "light.turn_off" : "light.turn_on", b.entity);
      set_busy(target, b.entity, [&b]() { return b.on_opt.until == 0; });
      if (b.on_opt.until == 0) b.on_s = b.on ? "on" : "off";
      opt_set(b.on_s, b.on_opt, b.on ? "off" : "on", now_ms());
      b.on = b.on_s == "on";
      render_bed(t->a);
      break;
    }
    case K_BED_PRESET: {
      Bed &b = bed[t->a];
      bed_apply_color(b, b.presets_rgb[t->b], b.presets_pct[t->b]);
      set_busy(target, b.entity);
      render_bed(t->a);
      break;
    }
    case K_CAM_SELECT:
      if (cams[t->b].used) {
        cam_selected = t->b;
        if (cam_playing) cam_play(true);  // switch the live feed to the other camera
        else render_camera();
      }
      break;
    case K_CAM_BUTTON: {
      CamBtn &cb = cam_btns[t->b];
      call_entity(toggle_action(cb.entity), cb.entity);
      if (is_valid_state(cb.state))
        set_busy(target, cb.entity, [&cb]() { return cb.opt.until == 0; });
      else
        set_busy(target, cb.entity);
      if (is_valid_state(cb.state)) {
        opt_set(cb.state, cb.opt, is_on_state(cb.state) ? "off" : "on", now_ms());
        render_camera();
      }
      break;
    }
    case K_CAM_REFRESH:  // the play / stop button
      cam_play(!cam_playing);
      break;
    case K_GO_CALENDAR:
      go(P_CALENDAR);
      break;
    case K_GO_WEATHER: {
      bool listed = false;
      for (int p : order) listed |= p == P_WEATHER;
      if (listed) go(P_WEATHER);
      break;
    }
    case K_SEC_TOGGLE: {
      if (sec.entity.empty() || !hooks.select_option) return;
      const std::string &st = sec_shown();
      std::string next = sec_is_home(st) || !is_valid_state(st) ? sec.arm_option : sec.home_option;
      hooks.select_option(sec.entity, next);
      set_busy(target, sec.entity, []() { return sec.pending.empty(); });
      sec.pending = next;  // show it now; HA confirms in a moment
      sec.pending_until = now_ms() + OPT_MS;
      render_security();
      break;
    }
    case K_ALERT_CLOSE:  // dismiss the alarms showing now; a new alarm shows the screen again
      for (int i = 0; i < safety.n; i++)
        if (safe_alarm(safety.sensors[i])) safety.sensors[i].dismissed = true;
      render_alert();
      if (current_page == P_SAVER) {
        if (hooks.set_backlight) hooks.set_backlight(brightness_day);
        go(P_HOME);
      }
      break;
    case K_WAKE:
      if (hooks.set_backlight) hooks.set_backlight(brightness_day);
      go(P_HOME);
      break;
    case K_LIST_GO:
      if (t->a >= 0 && t->a < (int) order.size()) go(order[t->a]);
      break;
    case K_RADAR_OPEN:
      radar_open();
      break;
    case K_RADAR_CLOSE:
      radar_close();
      break;
  }
}

// ------------------------------------------------------------------ building the UI
inline lv_obj_t *header(int page, const char *title, lv_obj_t **title_out = nullptr) {
  lv_obj_t *s = screens[page];
  lv_obj_t *t = label(s, fonts.f16, C_TEXT, 18, 16, 224, title);
  if (title_out) *title_out = t;
  lv_obj_t *c = label(s, fonts.f14, C_MUTED, 400, 18, 62, "--:--");
  lv_obj_set_style_text_align(c, LV_TEXT_ALIGN_RIGHT, 0);
  header_clocks.push_back(c);
  slide_clocks.push_back(slide_clock(c));
  return t;
}

// A tile: icon top-left, name and state at the bottom.
inline void build_tile(lv_obj_t *p, Tile &t, int g, int i, int x, int y, int w, int h, const lv_font_t *name_font,
                       int name_lines) {
  t.btn = button(p, x, y, w, h, C_TILE, 14);
  t.icon = label(t.btn, fonts.icon24, C_TEXT, 10, 8, 0, ICON_DEFAULT);
  int lh = lv_font_get_line_height(name_font);
  t.name_lbl = label(t.btn, name_font, C_TEXT, 10, h - 24 - lh * name_lines, w - 18, "");
  if (name_lines > 1) {  // wrap onto up to two lines, kept just above the state line
    lv_label_set_long_mode(t.name_lbl, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_height(t.name_lbl, LV_SIZE_CONTENT);
    lv_obj_set_style_max_height(t.name_lbl, lh * name_lines, 0);
    lv_obj_align(t.name_lbl, LV_ALIGN_BOTTOM_LEFT, 10, -24);
  }
  t.state_lbl = label(t.btn, fonts.f12, C_MUTED, 10, h - 22, w - 18, "");
  bind(t.btn, K_TILE, g, i);
}

// Home tiles: up to 6 -> 3 rows of big tiles (icon on top, name and state below);
// 7 or 8 -> 4 rows of compact tiles (small icon and state on top, name below).
inline void layout_home(int count) {
  bool compact = count > 6;
  int h = compact ? 62 : 84, gap = compact ? 8 : 8;
  for (int i = 0; i < 8; i++) {
    Tile &t = tiles[0][i];
    if (t.btn == nullptr) continue;
    int col = i % 2, row = i / 2;
    lv_obj_set_pos(t.btn, 246 + col * 113, 18 + row * (h + gap));
    lv_obj_set_size(t.btn, 103, h);
    if (compact) {
      lv_obj_set_style_text_font(t.icon, fonts.icon18, 0);
      lv_obj_set_pos(t.icon, 9, 9);
      lv_obj_set_pos(t.state_lbl, 32, 11);
      lv_obj_set_width(t.state_lbl, 64);
      lv_obj_set_style_text_align(t.state_lbl, LV_TEXT_ALIGN_RIGHT, 0);
      lv_obj_set_pos(t.name_lbl, 9, h - 26);
    } else {
      lv_obj_set_style_text_font(t.icon, fonts.icon24, 0);
      lv_obj_set_pos(t.icon, 10, 8);
      lv_obj_set_pos(t.state_lbl, 10, h - 22);
      lv_obj_set_width(t.state_lbl, 85);
      lv_obj_set_style_text_align(t.state_lbl, LV_TEXT_ALIGN_LEFT, 0);
      lv_obj_set_pos(t.name_lbl, 10, h - 24 - lv_font_get_line_height(fonts.f14));
    }
  }
}

inline void build_home() {
  lv_obj_t *s = screens[P_HOME];
  home_ui.clock = label(s, fonts.clock60, C_TEXT, 18, 12, 0, "--:--");
  slide_clocks.push_back(slide_clock(home_ui.clock));
  home_ui.date = label(s, fonts.f20, C_TEXT, 18, 80, 188, "");
  // status icons right of the clock: alarm lock, power source, open door, smoke/leak
  lv_obj_t *col = lv_obj_create(s);
  home_ui.st_col = col;
  plain(col);
  lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(col, false);
  lv_obj_set_pos(col, 206, 8);
  lv_obj_set_size(col, 28, 102);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(col, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(col, 6, 0);
  home_ui.st_lock = label(col, fonts.icon24, C_OK, 0, 0, 0, icon("shield-lock-open"));
  home_ui.st_power = label(col, fonts.icon24, C_OK, 0, 0, 0, "\U000F0079");
  home_ui.st_door = label(col, fonts.icon24, C_ALERT, 0, 0, 0, icon("door-open"));
  home_ui.st_safety = label(col, fonts.icon24, C_ALERT, 0, 0, 0, G_WATER_ALERT);
  for (auto *o : {home_ui.st_lock, home_ui.st_power, home_ui.st_door, home_ui.st_safety}) show(o, false);
  // next calendar event
  home_ui.ev_card = button(s, 18, 112, 216, 52, C_PANEL, 14);
  lv_obj_t *cal_icon = label(home_ui.ev_card, fonts.icon18, C_SKY, 12, 16, 0, icon("calendar"));
  (void) cal_icon;
  home_ui.ev_time = label(home_ui.ev_card, fonts.f12, C_SKY, 40, 8, 168, "");
  home_ui.ev_title = label(home_ui.ev_card, fonts.f14, C_TEXT, 40, 26, 168, "");
  bind(home_ui.ev_card, K_GO_CALENDAR);
  show(home_ui.ev_card, false);
  // weather card
  lv_obj_t *w = box(s, 18, 216, 216, 74, C_TILE, 16);
  bind(w, K_GO_WEATHER);  // tap: open the weather page
  lv_obj_set_style_bg_color(w, lv_color_hex(C_TILE2), LV_STATE_PRESSED);
  home_ui.w_icon = label(w, fonts.icon44, C_SKY, 12, 14, 0, weather_icon(""));
  home_ui.w_temp = label(w, fonts.f28, C_TEXT, 66, 12, 0, "--");
  home_ui.w_cond = label(w, fonts.f14, C_MUTED, 126, 20, 84, "");
  home_ui.w_sub = label(w, fonts.f12, C_MUTED, 66, 48, 144, "");
  // up to 8 tiles in 2 columns; layout_home() sizes them once the JSON says how many
  for (int i = 0; i < 8; i++) build_tile(s, tiles[0][i], 0, i, 246, 18, 103, 84, fonts.f14, 1);
  layout_home(6);
  status_lbl = label(s, fonts.f12, C_MUTED, 18, 186, 216, "");
}

inline void build_lights(int i) {
  int page = P_LIGHTS1 + i;
  lv_obj_t *s = screens[page];
  header(page, "Lights", &lights_title_lbl[i]);
  lights_count_lbl[i] = label(s, fonts.f14, C_MUTED, 250, 18, 140, "");
  for (int k = 0; k < 8; k++) {
    int col = k % 4, row = k / 4;
    build_tile(s, tiles[i + 1][k], i + 1, k, 18 + col * 113, 48 + row * 124, 103, 114, fonts.f14, 2);
  }
}

inline lv_obj_t *seg_button(lv_obj_t *p, int x, int y, int w, const char *text, lv_obj_t **lbl, Kind k, int a, int b) {
  lv_obj_t *btn = button(p, x, y, w, 40, C_TILE, 9);
  *lbl = label(btn, fonts.f14, 0xC9D1DA, 0, 0, 0, text);
  lv_obj_center(*lbl);
  bind(btn, k, a, b);
  return btn;
}

inline void build_climate(int i) {
  int page = P_CLIMATE1 + i;
  lv_obj_t *s = screens[page];
  Climate &c = clim[i];
  header(page, "AC", &c.title);
  c.status = label(s, fonts.f14, C_MUTED, 250, 18, 140, "");
  // target temperature card + big -/+ buttons (no gauge: dragging fought with page swipes)
  box(s, 18, 52, 220, 140, C_TILE, 16);
  lv_obj_t *t = label(s, fonts.f12, C_MUTED, 18, 72, 220, "Target");
  lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
  c.target_lbl = label(s, fonts.f48, C_TEXT, 18, 94, 220, "--");
  lv_obj_set_style_text_align(c.target_lbl, LV_TEXT_ALIGN_CENTER, 0);
  c.room_lbl = label(s, fonts.f12, C_MUTED, 18, 158, 220, "");
  lv_obj_set_style_text_align(c.room_lbl, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *minus = button(s, 18, 202, 105, 62, C_TILE2, 16);
  lv_obj_center(label(minus, fonts.icon44, C_TEXT, 0, 0, 0, icon("minus")));
  bind(minus, K_CLIM_STEP, i, -1);
  lv_obj_t *plus = button(s, 133, 202, 105, 62, C_TILE2, 16);
  lv_obj_center(label(plus, fonts.icon44, C_TEXT, 0, 0, 0, icon("plus")));
  bind(plus, K_CLIM_STEP, i, +1);
  // right column
  c.power = button(s, 252, 52, 210, 56, C_TILE, 14);
  inherit(label(c.power, fonts.icon24, C_TEXT, 14, 14, 0, icon("power")));
  inherit(label(c.power, fonts.f16, C_TEXT, 50, 18, 0, "Power"));
  c.power_lbl = inherit(label(c.power, fonts.f14, C_TEXT, 150, 19, 46, ""));
  lv_obj_set_style_text_align(c.power_lbl, LV_TEXT_ALIGN_RIGHT, 0);
  bind(c.power, K_CLIM_POWER, i);
  label(s, fonts.f12, C_MUTED, 252, 120, 0, "Mode");
  lv_obj_t *mb = box(s, 252, 138, 210, 48, C_TILE, 12);
  for (int k = 0; k < 4; k++) c.mode[k] = seg_button(mb, 4 + k * 51, 4, 47, HVAC_LABELS[k], &c.mode_lbl[k], K_CLIM_MODE, i, k);
  label(s, fonts.f12, C_MUTED, 252, 198, 0, "Fan");
  lv_obj_t *fb = box(s, 252, 216, 210, 48, C_TILE, 12);
  for (int k = 0; k < 4; k++) c.fan_btn[k] = seg_button(fb, 4 + k * 51, 4, 47, FAN_LABELS[k], &c.fan_lbl[k], K_CLIM_FAN, i, k);
}

inline void build_bed(int i) {
  int page = P_BED1 + i;
  lv_obj_t *s = screens[page];
  Bed &b = bed[i];
  header(page, "Bed lights", &b.title);
  label(s, fonts.f12, C_MUTED, 18, 46, 0, "Color");
  for (int k = 0; k < 8; k++) {
    int x = 18 + k * 56 + 4;
    b.swatch[k] = button(s, x, 70, 44, 44, b.colors[k], 22);
    lv_obj_set_style_outline_color(b.swatch[k], lv_color_hex(C_TEXT), 0);
    lv_obj_set_style_outline_pad(b.swatch[k], 3, 0);
    lv_obj_set_style_bg_color(b.swatch[k], lv_color_hex(b.colors[k]), LV_STATE_PRESSED);
    bind(b.swatch[k], K_BED_SWATCH, i, k);
    b.swatch_lbl[k] = label(s, fonts.f12, C_MUTED, x - 6, 120, 56, b.color_names[k].c_str());
    lv_obj_set_style_text_align(b.swatch_lbl[k], LV_TEXT_ALIGN_CENTER, 0);
  }
  label(s, fonts.f12, C_MUTED, 18, 146, 0, "Brightness");
  b.pct_lbl = label(s, fonts.f14, C_TEXT, 380, 145, 82, "");
  lv_obj_set_style_text_align(b.pct_lbl, LV_TEXT_ALIGN_RIGHT, 0);
  // -/+ buttons around a display-only bar (no slider: dragging fought with page swipes)
  lv_obj_t *dim = button(s, 18, 168, 64, 44, C_TILE2, 14);
  lv_obj_center(label(dim, fonts.icon24, C_TEXT, 0, 0, 0, icon("minus")));
  bind(dim, K_BED_STEP, i, -1);
  b.bar = lv_bar_create(s);
  lv_obj_set_pos(b.bar, 94, 183);
  lv_obj_set_size(b.bar, 292, 14);
  lv_bar_set_range(b.bar, 0, 100);
  lv_obj_set_clickable(b.bar, false);
  lv_obj_set_style_bg_color(b.bar, lv_color_hex(C_TILE2), LV_PART_MAIN);
  lv_obj_set_style_bg_opa(b.bar, LV_OPA_COVER, LV_PART_MAIN);
  lv_obj_set_style_radius(b.bar, 7, LV_PART_MAIN);
  lv_obj_set_style_radius(b.bar, 7, LV_PART_INDICATOR);
  lv_obj_t *bright = button(s, 398, 168, 64, 44, C_TILE2, 14);
  lv_obj_center(label(bright, fonts.icon24, C_TEXT, 0, 0, 0, icon("plus")));
  bind(bright, K_BED_STEP, i, +1);
  b.power = button(s, 18, 230, 160, 48, C_TILE, 14);
  inherit(label(b.power, fonts.icon24, C_TEXT, 36, 12, 0, icon("power")));
  b.power_lbl = inherit(label(b.power, fonts.f16, C_TEXT, 72, 15, 60, ""));
  bind(b.power, K_BED_POWER, i);
  for (int k = 0; k < 2; k++) {
    b.preset[k] = button(s, 188 + k * 142, 230, 132, 48, C_TILE, 14);
    lv_obj_t *dot = box(b.preset[k], 22, 19, 10, 10, b.presets_rgb[k], 5);
    (void) dot;
    b.preset_lbl[k] = label(b.preset[k], fonts.f14, C_TEXT, 42, 15, 84, "");
    bind(b.preset[k], K_BED_PRESET, i, k);
  }
}

inline void build_calendar() {
  lv_obj_t *s = screens[P_CALENDAR];
  header(P_CALENDAR, "Family calendar");
  cal_ui.today_hdr = label(s, fonts.f12, C_MUTED, 18, 48, 180, "TODAY");
  cal_ui.empty = label(s, fonts.f14, C_MUTED, 18, 72, 180, "Nothing else today");
  for (int k = 0; k < 2; k++) {
    cal_ui.card[k] = box(s, 18, 70 + k * 104, 180, 96, C_TILE, 12);
    cal_ui.card_time[k] = label(cal_ui.card[k], fonts.f12, C_SKY, 12, 10, 156, "");
    cal_ui.card_title[k] = lv_label_create(cal_ui.card[k]);
    lv_obj_set_style_text_font(cal_ui.card_title[k], fonts.f14, 0);
    lv_obj_set_style_text_color(cal_ui.card_title[k], lv_color_hex(C_TEXT), 0);
    lv_obj_set_pos(cal_ui.card_title[k], 12, 28);
    lv_obj_set_size(cal_ui.card_title[k], 156, 60);
    lv_label_set_long_mode(cal_ui.card_title[k], LV_LABEL_LONG_MODE_DOTS);
    lv_label_set_text(cal_ui.card_title[k], "");
    show(cal_ui.card[k], false);
  }
  lv_obj_t *list = box(s, 212, 46, 250, 244, C_PANEL, 12);
  for (int k = 0; k < 9; k++) {
    cal_ui.row_time[k] = label(list, fonts.f12, C_SKY, 12, 8 + k * 26, 56, "");
    cal_ui.row_text[k] = label(list, fonts.f14, C_TEXT, 72, 6 + k * 26, 168, "");
    show(cal_ui.row_time[k], false);
    show(cal_ui.row_text[k], false);
  }
}

inline void build_weather() {
  lv_obj_t *s = screens[P_WEATHER];
  header(P_WEATHER, "Weather", &wx_ui.place);
  wx_ui.icon = label(s, fonts.icon44, C_SKY, 18, 58, 0, weather_icon(""));
  wx_ui.temp = label(s, fonts.f48, C_TEXT, 76, 50, 120, "--");
  wx_ui.cond = label(s, fonts.f14, C_MUTED, 78, 104, 110, "");
  // "Rain radar" button, shown when the JSON has a radar block
  lv_obj_t *rb = radar_ui.btn = button(s, 18, 130, 180, 38, C_TILE, 10);
  lv_obj_set_style_border_width(rb, 1, 0);
  lv_obj_set_style_border_color(rb, lv_color_hex(C_LINE), 0);
  label(rb, fonts.icon18, C_SKY, 11, 9, 0, G_RADAR);
  label(rb, fonts.f14, C_TEXT, 38, 10, 0, "Rain radar");
  label(rb, fonts.f14, C_MUTED, 156, 10, 0, LV_SYMBOL_RIGHT);
  bind(rb, K_RADAR_OPEN);
  show(rb, false);
  lv_obj_t *st = box(s, 18, 178, 180, 112, C_TILE, 12);
  static const char *const names[4] = {"Humidity", "Wind", "UV index", "Pressure"};
  for (int k = 0; k < 4; k++) {
    int x = 12 + (k % 2) * 86, y = 12 + (k / 2) * 48;
    label(st, fonts.f12, C_MUTED, x, y, 0, names[k]);
    wx_ui.stat[k] = label(st, fonts.f16, C_TEXT, x, y + 16, 84, "--");
  }
  lv_obj_t *f = box(s, 212, 46, 250, 244, C_PANEL, 12);
  for (int k = 0; k < 5; k++) {
    int y = 10 + k * 46;
    wx_ui.f_day[k] = label(f, fonts.f14, C_TEXT, 12, y + 12, 52, "");
    wx_ui.f_icon[k] = label(f, fonts.icon24, 0xC9D1DA, 66, y + 6, 0, "");
    wx_ui.f_rain[k] = label(f, fonts.f12, C_SKY, 100, y + 14, 66, "");
    wx_ui.f_lo[k] = label(f, fonts.f14, C_MUTED, 172, y + 12, 32, "");
    lv_obj_set_style_text_align(wx_ui.f_lo[k], LV_TEXT_ALIGN_RIGHT, 0);
    wx_ui.f_hi[k] = label(f, fonts.f14, C_TEXT, 206, y + 12, 32, "");
    lv_obj_set_style_text_align(wx_ui.f_hi[k], LV_TEXT_ALIGN_RIGHT, 0);
  }
}

// The radar panel: on top of the Weather page, over a dimmed copy of it. A tap outside the
// panel or on X closes it; so does leaving the page (screensaver included).
inline void build_radar() {
  lv_obj_t *s = screens[P_WEATHER];
  lv_obj_t *r = radar_ui.root = box(s, 0, 0, 480, 320, 0x000000, 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_70, 0);
  bind(r, K_RADAR_CLOSE);
  lv_obj_t *p = box(r, 12, 12, 456, 296, C_PANEL, 14);
  lv_obj_set_clickable(p, true);  // taps on the panel itself do nothing (and don't close it)
  label(p, fonts.icon24, C_SKY, 14, 14, 0, G_RADAR);
  label(p, fonts.f16, C_TEXT, 46, 17, 0, "Rain radar");
  radar_ui.time = label(p, fonts.f14, C_MUTED, 56 + text_width(fonts.f16, "Rain radar"), 19, 190, "");
  lv_obj_t *x = button(p, 456 - 6 - 44, 6, 44, 44, C_TILE2, 22);
  lv_obj_t *xi = label(x, fonts.icon24, C_TEXT, 0, 0, 0, G_CLOSE);
  lv_obj_center(xi);
  bind(x, K_RADAR_CLOSE);
  // the map: radarfeed's 444 x 226 picture
  lv_obj_t *m = box(p, 6, 56, 444, 226, 0x121820, 10);
  lv_obj_set_style_clip_corner(m, true, 0);
  radar_ui.img = lv_image_create(m);
  lv_obj_set_pos(radar_ui.img, 0, 0);
  lv_obj_set_size(radar_ui.img, 444, 226);
  show(radar_ui.img, false);
  // the radar is centred on the configured point: mark it
  lv_obj_t *ring = radar_ui.marker = box(m, 222 - 8, 113 - 8, 16, 16, 0xFFFFFF, 8);
  lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_width(ring, 2, 0);
  lv_obj_set_style_border_color(ring, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_border_opa(ring, LV_OPA_60, 0);
  box(ring, 2, 2, 8, 8, 0xFFFFFF, 4);  // children sit inside the border: 12 x 12 left, dot centred
  show(ring, false);  // shown with the first picture
  // legend: light to heavy, RainViewer's "Universal Blue" colours
  lv_obj_t *lg = box(m, 8, 226 - 8 - 22, 156, 22, C_BG, 6);
  lv_obj_set_style_bg_opa(lg, LV_OPA_80, 0);
  label(lg, fonts.f12, C_MUTED, 8, 4, 0, "Light");
  static const uint32_t steps[5] = {0x88DDEE, 0x1BAEE2, 0x005588, 0xFFD200, 0xFF4400};
  for (int k = 0; k < 5; k++) box(lg, 46 + k * 12, 8, 12, 6, steps[k], k == 0 || k == 4 ? 3 : 0);
  label(lg, fonts.f12, C_MUTED, 112, 4, 0, "Heavy");
  lv_obj_t *by = label(m, fonts.f12, C_MUTED, 444 - 8 - 90, 226 - 8 - 16, 90, "RainViewer");
  lv_obj_set_style_text_align(by, LV_TEXT_ALIGN_RIGHT, 0);
  radar_ui.msg = label(m, fonts.f14, C_TEXT, 0, 104, 444, "");
  lv_obj_set_style_text_align(radar_ui.msg, LV_TEXT_ALIGN_CENTER, 0);
  show(r, false);
}

inline void build_energy() {
  lv_obj_t *s = screens[P_ENERGY];
  header(P_ENERGY, "Energy");
  static const char *const names[4] = {"Solar", "Home", "Battery", "Grid"};
  static const char *const icons[4] = {"solar", "house-power", "battery", "grid"};
  static const uint32_t colors[4] = {C_AMBER, C_TEXT, C_GREEN, C_MUTED};
  for (int k = 0; k < 4; k++) {
    lv_obj_t *t = box(s, 18 + k * 113, 46, 103, 96, C_TILE, 14);
    label(t, fonts.icon18, colors[k], 10, 10, 0, icon(icons[k]));
    label(t, fonts.f12, C_MUTED, 32, 12, 66, names[k]);
    en_ui.val[k] = label(t, fonts.f28, C_TEXT, 10, 36, 86, "--");
    en_ui.sub[k] = label(t, fonts.f12, C_MUTED, 10, 72, 86, "");
  }
  lv_obj_t *p = box(s, 18, 152, 444, 138, C_PANEL, 14);
  label(p, fonts.f12, C_MUTED, 14, 10, 0, "TODAY");
  en_ui.yday = label(p, fonts.f12, C_MUTED, 180, 10, 250, "");
  lv_obj_set_style_text_align(en_ui.yday, LV_TEXT_ALIGN_RIGHT, 0);
  static const char *const bars[3] = {"Used", "Solar", "Bought from grid"};
  static const uint32_t bar_colors[3] = {C_TEXT, C_AMBER, 0x8D97A5};
  for (int k = 0; k < 3; k++) {
    int y = 34 + k * 34;
    label(p, fonts.f14, C_TEXT, 14, y, 200, bars[k]);
    en_ui.bar_val[k] = label(p, fonts.f14, C_TEXT, 280, y, 150, "");
    lv_obj_set_style_text_align(en_ui.bar_val[k], LV_TEXT_ALIGN_RIGHT, 0);
    en_ui.bar[k] = lv_bar_create(p);
    lv_obj_set_pos(en_ui.bar[k], 14, y + 20);
    lv_obj_set_size(en_ui.bar[k], 416, 8);
    lv_bar_set_range(en_ui.bar[k], 0, 100);
    lv_obj_set_style_bg_color(en_ui.bar[k], lv_color_hex(C_TILE2), LV_PART_MAIN);
    lv_obj_set_style_bg_color(en_ui.bar[k], lv_color_hex(bar_colors[k]), LV_PART_INDICATOR);
  }
}

inline void build_camera() {
  lv_obj_t *s = screens[P_CAMERA];
  lv_obj_set_style_bg_color(s, lv_color_hex(0x000000), 0);
  cam_ui.img = lv_image_create(s);
  lv_obj_set_size(cam_ui.img, 480, 320);
  lv_obj_set_pos(cam_ui.img, 0, 0);
  lv_image_set_inner_align(cam_ui.img, LV_IMAGE_ALIGN_CENTER);
  show(cam_ui.img, false);
  cam_ui.msg = label(s, fonts.f14, C_MUTED, 0, 150, 480, "Loading camera...");
  lv_obj_set_style_text_align(cam_ui.msg, LV_TEXT_ALIGN_CENTER, 0);
  show(cam_ui.msg, false);
  // big PLAY button in the middle of the picture area
  cam_ui.play = button(s, 170, 70, 140, 120, C_BG, 24);
  lv_obj_set_style_bg_opa(cam_ui.play, LV_OPA_80, 0);
  lv_obj_set_style_border_color(cam_ui.play, lv_color_hex(C_TEXT), 0);
  lv_obj_set_style_border_opa(cam_ui.play, LV_OPA_30, 0);
  lv_obj_set_style_border_width(cam_ui.play, 2, 0);
  lv_obj_t *pi = label(cam_ui.play, fonts.icon44, C_TEXT, 0, 0, 0, icon("play"));
  lv_obj_align(pi, LV_ALIGN_CENTER, 0, -14);
  lv_obj_t *pl = label(cam_ui.play, fonts.f16, C_TEXT, 0, 0, 0, "PLAY");
  lv_obj_align(pl, LV_ALIGN_CENTER, 0, 30);
  bind(cam_ui.play, K_CAM_REFRESH);
  // bottom bar
  cam_ui.sel_box = box(s, 12, 238, 188, 48, C_BG, 14);
  lv_obj_set_style_bg_opa(cam_ui.sel_box, LV_OPA_80, 0);
  for (int k = 0; k < 2; k++) {
    cam_ui.sel[k] = button(cam_ui.sel_box, 4 + k * 92, 4, 88, 40, C_BG, 10);
    cam_ui.sel_lbl[k] = label(cam_ui.sel[k], fonts.f14, C_TEXT, 0, 0, 80, "");
    lv_obj_set_style_text_align(cam_ui.sel_lbl[k], LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_center(cam_ui.sel_lbl[k]);
    bind(cam_ui.sel[k], K_CAM_SELECT, 0, k);
  }
  for (int k = 0; k < 2; k++) {
    cam_ui.btn[k] = button(s, 222 + k * 96, 240, 88, 44, C_BG, 12);
    lv_obj_set_style_bg_opa(cam_ui.btn[k], LV_OPA_80, 0);
    cam_ui.btn_icon[k] = inherit(label(cam_ui.btn[k], fonts.icon18, C_TEXT, 10, 12, 0, ""));
    cam_ui.btn_lbl[k] = inherit(label(cam_ui.btn[k], fonts.f12, C_TEXT, 32, 14, 52, ""));
    bind(cam_ui.btn[k], K_CAM_BUTTON, 0, k);
  }
  cam_ui.ctl = button(s, 418, 240, 44, 44, C_BG, 12);
  lv_obj_set_style_bg_opa(cam_ui.ctl, LV_OPA_80, 0);
  cam_ui.ctl_icon = label(cam_ui.ctl, fonts.icon24, C_TEXT, 0, 0, 0, icon("play"));
  lv_obj_center(cam_ui.ctl_icon);
  bind(cam_ui.ctl, K_CAM_REFRESH);
}

inline void build_station() {
  lv_obj_t *s = screens[P_STATION];
  header(P_STATION, "Weather station", &st_ui.title);
  lv_obj_set_width(st_ui.title, 140);
  st_ui.batt = label(s, fonts.f12, C_MUTED, 162, 20, 150, "");
  // outside temperature
  lv_obj_t *a = box(s, 18, 48, 132, 132, C_TILE, 16);
  label(a, fonts.f12, C_MUTED, 14, 12, 0, "Outside");
  st_ui.temp = label(a, fonts.f40, C_AMBER, 12, 44, 116, "--");
  st_ui.feels = label(a, fonts.f12, 0xC9D1DA, 14, 104, 112, "");
  // humidity
  lv_obj_t *h = box(s, 160, 48, 122, 132, C_TILE, 16);
  label(h, fonts.f12, C_MUTED, 14, 12, 0, "Humidity");
  st_ui.hum = label(h, fonts.f40, C_BLUE, 12, 44, 106, "--");
  st_ui.dew = label(h, fonts.f12, 0xC9D1DA, 14, 104, 104, "");
  // wind: compass ring with a dot for the direction, speed in the middle
  lv_obj_t *w = box(s, 292, 48, 170, 132, C_TILE, 16);
  st_ui.ring = lv_obj_create(w);
  plain(st_ui.ring);
  lv_obj_set_clickable(st_ui.ring, false);
  lv_obj_set_pos(st_ui.ring, 8, 24);
  lv_obj_set_size(st_ui.ring, 84, 84);
  lv_obj_set_style_radius(st_ui.ring, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_bg_opa(st_ui.ring, LV_OPA_TRANSP, 0);
  lv_obj_set_style_border_color(st_ui.ring, lv_color_hex(0x2A313B), 0);
  lv_obj_set_style_border_width(st_ui.ring, 6, 0);
  static const char *const NESW[4] = {"N", "E", "S", "W"};
  static const int NX[4] = {0, 27, 0, -27}, NY[4] = {-27, 0, 27, 0};
  for (int k = 0; k < 4; k++) {
    lv_obj_t *l = label(st_ui.ring, fonts.f12, C_MUTED, 0, 0, 0, NESW[k]);
    lv_obj_align(l, LV_ALIGN_CENTER, NX[k], NY[k]);
  }
  st_ui.speed = label(st_ui.ring, fonts.f16, C_TEXT, 0, 0, 0, "--");
  lv_obj_align(st_ui.speed, LV_ALIGN_CENTER, 0, -5);
  st_ui.unit = label(st_ui.ring, fonts.f12, C_MUTED, 0, 0, 0, station.wind_unit.c_str());
  lv_obj_align(st_ui.unit, LV_ALIGN_CENTER, 0, 9);
  st_ui.dot = box(w, 0, 0, 12, 12, C_BLUE, 6);
  show(st_ui.dot, false);
  label(w, fonts.f12, C_MUTED, 100, 12, 0, "Wind");
  st_ui.dir = label(w, fonts.f20, C_TEXT, 100, 28, 64, "--");
  st_ui.deg = label(w, fonts.f12, C_MUTED, 100, 52, 64, "");
  label(w, fonts.f12, C_MUTED, 100, 76, 0, "Gust");
  st_ui.gust = label(w, fonts.f16, C_AMBER, 100, 94, 64, "--");
  // bottom row
  static const char *const names[4] = {"Rain today", "Pressure", "UV index", "Heat index"};
  static const uint32_t colors[4] = {C_BLUE, C_TEXT, C_TEXT, C_TEXT};
  for (int k = 0; k < 4; k++) {
    lv_obj_t *t = box(s, 18 + k * 113, 190, 103, 100, C_TILE, 14);
    label(t, fonts.f12, C_MUTED, 12, 10, 84, names[k]);
    st_ui.val[k] = label(t, fonts.f20, colors[k], 12, 38, 86, "--");
    st_ui.sub[k] = label(t, fonts.f12, C_MUTED, 12, 72, 86, "");
  }
}

inline void build_security() {
  lv_obj_t *s = screens[P_SECURITY];
  header(P_SECURITY, "Security");
  // alarm status and the arm/disarm button
  lv_obj_t *l = box(s, 18, 48, 186, 242, C_TILE, 16);
  sec_ui.circle = box(l, 57, 12, 72, 72, C_OK, 36);
  lv_obj_set_style_bg_opa(sec_ui.circle, LV_OPA_20, 0);
  sec_ui.icon = label(sec_ui.circle, fonts.icon44, C_OK, 0, 0, 0, icon("shield-lock-open"));
  lv_obj_center(sec_ui.icon);
  sec_ui.state = label(l, fonts.f28, C_OK, 0, 92, 186, "--");
  lv_obj_set_style_text_align(sec_ui.state, LV_TEXT_ALIGN_CENTER, 0);
  sec_ui.sub = label(l, fonts.f12, C_MUTED, 0, 128, 186, "");
  lv_obj_set_style_text_align(sec_ui.sub, LV_TEXT_ALIGN_CENTER, 0);
  sec_ui.btn = button(l, 14, 176, 158, 52, C_ALERT_BG, 14);
  lv_obj_t *row = lv_obj_create(sec_ui.btn);
  plain(row);
  lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(row, false);
  lv_obj_set_event_bubble(row, true);
  lv_obj_set_size(row, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_center(row);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 8, 0);
  sec_ui.btn_icon = label(row, fonts.icon24, 0xFFFFFF, 0, 0, 0, icon("shield-lock"));
  sec_ui.btn_lbl = label(row, fonts.f16, 0xFFFFFF, 0, 0, 0, "Arm Home");
  bind(sec_ui.btn, K_SEC_TOGGLE);
  // open doors and windows
  lv_obj_t *r = box(s, 216, 48, 246, 242, C_TILE, 16);
  label(r, fonts.f14, C_MUTED, 14, 14, 150, "Doors & windows");
  sec_ui.badge = box(r, 166, 11, 66, 22, C_ALERT_BG, 11);
  sec_ui.badge_lbl = label(sec_ui.badge, fonts.f12, 0xFFFFFF, 0, 0, 0, "");
  lv_obj_center(sec_ui.badge_lbl);
  for (int k = 0; k < SEC_ROWS; k++) {
    sec_ui.row[k] = box(r, 12, 42 + k * 44, 222, 38, 0x2A1E22, 12);
    sec_ui.row_icon[k] = label(sec_ui.row[k], fonts.icon24, C_ALERT, 8, 7, 0, icon("door-open"));
    sec_ui.row_name[k] = label(sec_ui.row[k], fonts.f14, C_TEXT, 40, 10, 128, "");
    sec_ui.row_state[k] = label(sec_ui.row[k], fonts.f12, C_ALERT, 170, 12, 44, "");
    lv_obj_set_style_text_align(sec_ui.row_state[k], LV_TEXT_ALIGN_RIGHT, 0);
    show(sec_ui.row[k], false);
  }
  sec_ui.empty = label(r, fonts.f14, C_MUTED, 0, 104, 246, "Everything is closed");
  lv_obj_set_style_text_align(sec_ui.empty, LV_TEXT_ALIGN_CENTER, 0);
  label(r, fonts.icon18, C_OK, 14, 214, 0, "\U000F012C");  // check
  sec_ui.footer = label(r, fonts.f12, C_MUTED, 38, 216, 196, "");
}

inline void build_safety() {
  lv_obj_t *s = screens[P_SAFETY];
  header(P_SAFETY, "Safety");
  // overall status
  lv_obj_t *l = box(s, 18, 48, 186, 242, C_TILE, 16);
  safe_ui.circle = box(l, 57, 16, 72, 72, C_OK, 36);
  lv_obj_set_style_bg_opa(safe_ui.circle, LV_OPA_20, 0);
  safe_ui.icon = label(safe_ui.circle, fonts.icon44, C_OK, 0, 0, 0, G_SHIELD_CHECK);
  lv_obj_center(safe_ui.icon);
  safe_ui.state = label(l, fonts.f28, C_OK, 0, 100, 186, "--");
  lv_obj_set_style_text_align(safe_ui.state, LV_TEXT_ALIGN_CENTER, 0);
  safe_ui.sub = label(l, fonts.f14, C_MUTED, 8, 138, 170, "");
  lv_obj_set_style_text_align(safe_ui.sub, LV_TEXT_ALIGN_CENTER, 0);
  safe_ui.count = label(l, fonts.f12, C_MUTED, 8, 200, 170, "");
  lv_obj_set_style_text_align(safe_ui.count, LV_TEXT_ALIGN_CENTER, 0);
  // every sensor
  lv_obj_t *r = box(s, 216, 48, 246, 242, C_TILE, 16);
  label(r, fonts.f14, C_MUTED, 14, 10, 120, "Sensors");
  safe_ui.footer = label(r, fonts.f12, C_MUTED, 120, 12, 112, "");
  lv_obj_set_style_text_align(safe_ui.footer, LV_TEXT_ALIGN_RIGHT, 0);
  for (int k = 0; k < SAFE_ROWS; k++) {
    safe_ui.row[k] = box(r, 8, 34 + k * 29, 230, 27, 0x2A1E22, 9);
    safe_ui.row_icon[k] = label(safe_ui.row[k], fonts.icon18, C_MUTED, 8, 4, 0, icon("smoke-detector-variant"));
    safe_ui.row_name[k] = label(safe_ui.row[k], fonts.f14, C_TEXT, 34, 5, 124, "");
    safe_ui.row_state[k] = label(safe_ui.row[k], fonts.f12, C_OK, 160, 6, 62, "");
    lv_obj_set_style_text_align(safe_ui.row_state[k], LV_TEXT_ALIGN_RIGHT, 0);
    show(safe_ui.row[k], false);
  }
}

// The red alarm screen sits on LVGL's top layer, above every page and the screensaver.
inline void build_alert() {
  lv_obj_t *o = lv_obj_create(lv_layer_top());
  alert_ui.root = o;
  plain(o);
  lv_obj_set_size(o, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_radius(o, 0, 0);
  lv_obj_set_style_bg_color(o, lv_color_hex(0xB3261E), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  lv_obj_set_clickable(o, true);  // swallow taps so the page below gets none
  alert_ui.icon = label(o, fonts.icon44, 0xFFFFFF, 0, 0, 0, G_WATER_ALERT);
  lv_obj_align(alert_ui.icon, LV_ALIGN_TOP_MID, 0, 34);
  alert_ui.title = label(o, fonts.f28, 0xFFFFFF, 0, 96, 480, "");
  lv_obj_set_style_text_align(alert_ui.title, LV_TEXT_ALIGN_CENTER, 0);
  alert_ui.names = lv_label_create(o);
  lv_obj_set_style_text_font(alert_ui.names, fonts.f20, 0);
  lv_obj_set_style_text_color(alert_ui.names, lv_color_hex(0xFFFFFF), 0);
  lv_obj_set_style_text_align(alert_ui.names, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(alert_ui.names, 4, 0);
  lv_obj_set_width(alert_ui.names, 440);
  lv_label_set_long_mode(alert_ui.names, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_max_height(alert_ui.names, 104, 0);
  lv_label_set_text(alert_ui.names, "");
  lv_obj_align(alert_ui.names, LV_ALIGN_TOP_MID, 0, 142);
  alert_ui.since = label(o, fonts.f16, 0xFFD9D6, 0, 278, 480, "");
  lv_obj_set_style_text_align(alert_ui.since, LV_TEXT_ALIGN_CENTER, 0);
  // the X, top right: a big round button that is easy to hit in the dark
  lv_obj_t *x = button(o, 410, 14, 56, 56, 0xFFFFFF, 28);
  lv_obj_set_style_bg_opa(x, LV_OPA_20, 0);
  lv_obj_set_style_bg_color(x, lv_color_hex(0xFFFFFF), LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(x, LV_OPA_50, LV_STATE_PRESSED);
  lv_obj_set_ext_click_area(x, 14);
  lv_obj_t *xi = label(x, fonts.icon24, 0xFFFFFF, 0, 0, 0, G_CLOSE);
  lv_obj_center(xi);
  bind(x, K_ALERT_CLOSE);
  show(o, false);
}

inline void build_saver() {
  lv_obj_t *s = screens[P_SAVER];
  lv_obj_set_style_bg_color(s, lv_color_hex(0x000000), 0);
  saver_ui.greeting = label(s, fonts.f20, C_AMBER, 0, 26, 480, "");
  lv_obj_set_style_text_align(saver_ui.greeting, LV_TEXT_ALIGN_CENTER, 0);
  saver_ui.clock = label(s, fonts.clock120, 0xD8DDE3, 0, 52, 480, "--:--");
  lv_obj_set_style_text_align(saver_ui.clock, LV_TEXT_ALIGN_CENTER, 0);
  slide_clocks.push_back(slide_clock(saver_ui.clock));
  saver_ui.date = label(s, fonts.f28, 0xD8DDE3, 0, 180, 480, "");
  lv_obj_set_style_text_align(saver_ui.date, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_t *row = lv_obj_create(s);
  plain(row);
  lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(row, false);
  lv_obj_set_size(row, LV_SIZE_CONTENT, 48);
  lv_obj_align(row, LV_ALIGN_TOP_MID, 0, 232);
  lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(row, 12, 0);
  saver_ui.w_icon = lv_label_create(row);
  lv_obj_set_style_text_font(saver_ui.w_icon, fonts.icon44, 0);
  lv_obj_set_style_text_color(saver_ui.w_icon, lv_color_hex(C_SKY), 0);
  saver_ui.w_temp = lv_label_create(row);
  lv_obj_set_style_text_font(saver_ui.w_temp, fonts.f28, 0);
  lv_obj_set_style_text_color(saver_ui.w_temp, lv_color_hex(0xD8DDE3), 0);
  lv_obj_t *col = lv_obj_create(row);
  plain(col);
  lv_obj_set_style_bg_opa(col, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(col, false);
  lv_obj_set_size(col, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
  saver_ui.w_cond = lv_label_create(col);
  lv_obj_set_style_text_font(saver_ui.w_cond, fonts.f14, 0);
  lv_obj_set_style_text_color(saver_ui.w_cond, lv_color_hex(0xD8DDE3), 0);
  saver_ui.w_sub = lv_label_create(col);
  lv_obj_set_style_text_font(saver_ui.w_sub, fonts.f12, 0);
  lv_obj_set_style_text_color(saver_ui.w_sub, lv_color_hex(0x8A94A1), 0);
  // room temperature and humidity (JSON room_temperature / room_humidity), after a divider
  saver_ui.room_sep = lv_obj_create(row);
  plain(saver_ui.room_sep);
  lv_obj_set_clickable(saver_ui.room_sep, false);
  lv_obj_set_size(saver_ui.room_sep, 2, 36);
  lv_obj_set_style_bg_color(saver_ui.room_sep, lv_color_hex(0x2A3038), 0);
  lv_obj_set_style_bg_opa(saver_ui.room_sep, LV_OPA_COVER, 0);
  saver_ui.room_t_icon = label(row, fonts.icon24, C_AMBER, 0, 0, 0, icon("home-thermometer"));
  saver_ui.room_t = label(row, fonts.f28, 0xD8DDE3, 0, 0, 0, "");
  saver_ui.room_h_icon = label(row, fonts.icon24, C_SKY, 0, 0, 0, icon("water-percent"));
  saver_ui.room_h = label(row, fonts.f28, 0xD8DDE3, 0, 0, 0, "");
  lv_obj_set_style_margin_right(saver_ui.room_t_icon, -8, 0);  // keep each icon close to its value
  lv_obj_set_style_margin_right(saver_ui.room_h_icon, -8, 0);
  for (auto *o : {saver_ui.room_sep, saver_ui.room_t_icon, saver_ui.room_t, saver_ui.room_h_icon, saver_ui.room_h}) show(o, false);
  for (auto *l : {saver_ui.w_icon, saver_ui.w_temp, saver_ui.w_cond, saver_ui.w_sub}) lv_label_set_text(l, "");
  // status icons, top right
  lv_obj_t *sc = lv_obj_create(s);
  plain(sc);
  lv_obj_set_style_bg_opa(sc, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(sc, false);
  lv_obj_set_pos(sc, 434, 16);
  lv_obj_set_size(sc, 30, 136);
  lv_obj_set_flex_flow(sc, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_flex_align(sc, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_row(sc, 10, 0);
  saver_ui.st_lock = label(sc, fonts.icon24, C_OK, 0, 0, 0, icon("shield-lock-open"));
  saver_ui.st_power = label(sc, fonts.icon24, C_OK, 0, 0, 0, "\U000F0079");
  saver_ui.st_door = label(sc, fonts.icon24, C_ALERT, 0, 0, 0, icon("door-open"));
  saver_ui.st_safety = label(sc, fonts.icon24, C_ALERT, 0, 0, 0, G_WATER_ALERT);
  for (auto *o : {saver_ui.st_lock, saver_ui.st_power, saver_ui.st_door, saver_ui.st_safety}) show(o, false);
  // any tap wakes the screen
  lv_obj_set_clickable(s, true);
  lv_obj_add_event_cb(s, on_event, LV_EVENT_CLICKED, new Tag{K_WAKE, 0, 0});
}

inline void build_dots() {
  dots_row = lv_obj_create(lv_layer_top());
  plain(dots_row);
  lv_obj_set_style_bg_opa(dots_row, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(dots_row, false);
  lv_obj_set_size(dots_row, 300, 6);
  lv_obj_align(dots_row, LV_ALIGN_BOTTOM_MID, 0, -8);
  lv_obj_set_flex_flow(dots_row, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(dots_row, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(dots_row, 6, 0);
  for (int i = 0; i < P_COUNT; i++) {
    dots[i] = lv_obj_create(dots_row);
    plain(dots[i]);
    lv_obj_set_clickable(dots[i], false);
    lv_obj_set_size(dots[i], 6, 6);
    lv_obj_set_style_radius(dots[i], 3, 0);
    lv_obj_set_style_bg_opa(dots[i], LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(dots[i], lv_color_hex(C_DIM), 0);
  }
}

// ------------------------------------------------------------------ screen list
// Swipe up on any page: a grid of all pages (JSON order), each a rounded square with the
// page's icon tinted in its colour and its name below. The page on screen has a solid
// square and a white name. A tap opens that page; swiping down goes Home.
struct ListUI {
  lv_obj_t *root = nullptr;
  lv_obj_t *cell[P_COUNT] = {}, *sq[P_COUNT] = {}, *icon[P_COUNT] = {}, *name[P_COUNT] = {};
};
inline ListUI list_ui;

inline const char *page_default_name(int pg) {
  switch (pg) {
    case P_HOME: return "Home";
    case P_CLIMATE1: case P_CLIMATE2: return "AC";
    case P_LIGHTS1: case P_LIGHTS2: return "Lights";
    case P_BED1: case P_BED2: return "Bed lights";
    case P_CALENDAR: return "Calendar";
    case P_WEATHER: return "Weather";
    case P_STATION: return "Station";
    case P_ENERGY: return "Energy";
    case P_CAMERA: return "Camera";
    case P_SECURITY: return "Security";
    case P_SAFETY: return "Safety";
    default: return "";
  }
}
inline const char *page_default_icon(int pg) {
  switch (pg) {
    case P_HOME: return icon("home");
    case P_CLIMATE1: case P_CLIMATE2: return icon("air-conditioner");
    case P_LIGHTS1: case P_LIGHTS2: return icon("lightbulb-group");
    case P_BED1: case P_BED2: return icon("bed");
    case P_CALENDAR: return icon("calendar");
    case P_WEATHER: return G_WEATHER;
    case P_STATION: return G_WINDY;
    case P_ENERGY: return icon("solar-power");
    case P_CAMERA: return icon("cctv");
    case P_SECURITY: return icon("shield-home");
    case P_SAFETY: return icon("smoke-detector");
    default: return ICON_DEFAULT;
  }
}
static const uint32_t C_VIOLET = 0xC9B6FF;
inline uint32_t page_color(int pg) {
  if (pg >= 0 && pg < P_COUNT && page_rgb[pg] >= 0) return (uint32_t) page_rgb[pg];
  switch (pg) {
    case P_CLIMATE1: case P_CLIMATE2: return C_BLUE;
    case P_LIGHTS1: case P_LIGHTS2: case P_BED1: case P_BED2: return C_AMBER;
    case P_CALENDAR: case P_WEATHER: case P_STATION: return C_SKY;
    case P_ENERGY: case P_SAFETY: return C_GREEN;
    case P_CAMERA: return C_VIOLET;
    case P_SECURITY: return C_RED;
    default: return C_TEXT;
  }
}

// First code point of a UTF-8 string.
inline uint32_t utf8_first(const char *s) {
  const uint8_t *u = (const uint8_t *) s;
  if (u[0] < 0x80) return u[0];
  if ((u[0] & 0xE0) == 0xC0) return ((u[0] & 0x1F) << 6) | (u[1] & 0x3F);
  if ((u[0] & 0xF0) == 0xE0) return ((u[0] & 0x0F) << 12) | ((u[1] & 0x3F) << 6) | (u[2] & 0x3F);
  return ((u[0] & 0x07) << 18) | ((u[1] & 0x3F) << 12) | ((u[2] & 0x3F) << 6) | (u[3] & 0x3F);
}
// The 32 px icon font only has the default page icons; others are drawn at 24 px.
inline const lv_font_t *list_icon_font(const std::string &glyph) {
  lv_font_glyph_dsc_t d;
  if (fonts.icon32 != nullptr && lv_font_get_glyph_dsc(fonts.icon32, &d, utf8_first(glyph.c_str()), 0) &&
      d.box_w > 0)
    return fonts.icon32;
  return fonts.icon24;
}

static const int LIST_SQ = 56;  // icon square, px

inline void build_list() {
  lv_obj_t *r = lv_obj_create(lv_layer_top());
  plain(r);
  lv_obj_set_size(r, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(r, lv_color_hex(C_BG), 0);
  lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(r, 0, 0);
  list_ui.root = r;
  // grab handle: hints that the sheet swipes down
  lv_obj_t *hd = box(r, 0, 6, 36, 4, C_DIM, 2);
  lv_obj_align(hd, LV_ALIGN_TOP_MID, 0, 6);
  label(r, fonts.f20, C_TEXT, 16, 15, 0, "Screens");
  lv_obj_t *hint = lv_obj_create(r);
  plain(hint);
  lv_obj_set_style_bg_opa(hint, LV_OPA_TRANSP, 0);
  lv_obj_set_clickable(hint, false);
  lv_obj_set_size(hint, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(hint, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(hint, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
  lv_obj_set_style_pad_column(hint, 4, 0);
  label(hint, fonts.f12, C_MUTED, 0, 0, 0, LV_SYMBOL_DOWN);
  label(hint, fonts.f12, C_MUTED, 0, 0, 0, "Swipe down for Home");
  lv_obj_align(hint, LV_ALIGN_TOP_RIGHT, -16, 20);
  for (int i = 0; i < P_COUNT; i++) {
    // the whole cell (square + name) is the touch target
    lv_obj_t *c = lv_obj_create(r);
    plain(c);
    lv_obj_set_style_bg_opa(c, LV_OPA_TRANSP, 0);
    lv_obj_set_flex_flow(c, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(c, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_row(c, 6, 0);
    bind(c, K_LIST_GO, i);
    list_ui.cell[i] = c;
    lv_obj_t *sq = lv_obj_create(c);
    plain(sq);
    lv_obj_set_clickable(sq, false);
    lv_obj_add_flag(sq, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_size(sq, LIST_SQ, LIST_SQ);
    lv_obj_set_style_radius(sq, 18, 0);
    lv_obj_set_style_bg_opa(sq, LV_OPA_COVER, 0);
    list_ui.sq[i] = sq;
    list_ui.icon[i] = label(sq, fonts.icon24, C_TEXT, 0, 0, 0, "");
    lv_obj_center(list_ui.icon[i]);
    list_ui.name[i] = label(c, fonts.f12, C_MUTED, 0, 0, 0, "");
    lv_label_set_long_mode(list_ui.name[i], LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_style_text_align(list_ui.name[i], LV_TEXT_ALIGN_CENTER, 0);
    show(c, false);
  }
  show(r, false);
}

// Lays the cells out for the pages in the JSON and marks the page on screen.
inline void render_list() {
  if (list_ui.root == nullptr) return;
  int n = std::min((int) order.size(), (int) P_COUNT);
  int sw = screen_w(), sh = screen_h();
  int cols = n <= 4 ? std::max(n, 1) : n <= 8 ? 4 : 5;  // up to 15: 5 x 3
  int rows = std::max(1, (n + cols - 1) / cols);
  const int M = 12, TOP = 50, BOTTOM = 8;
  int cw = (sw - 2 * M) / cols;
  int ch = std::min(100, (sh - TOP - BOTTOM) / std::max(rows, 3));
  int x0 = (sw - cols * cw) / 2;
  for (int i = 0; i < P_COUNT; i++) {
    lv_obj_t *c = list_ui.cell[i];
    if (i >= n) {
      show(c, false);
      continue;
    }
    int pg = order[i];
    bool cur = pg == current_page;
    uint32_t col = page_color(pg);
    lv_obj_set_pos(c, x0 + (i % cols) * cw, TOP + (i / cols) * ch);
    lv_obj_set_size(c, cw, ch);
    // tinted square (the page colour at 15% over the background), solid for the page on screen
    lv_obj_set_style_bg_color(list_ui.sq[i], cur ? lv_color_hex(col) : lv_color_mix(lv_color_hex(col), lv_color_hex(C_BG), 38), 0);
    const std::string &g = page_icon[pg].empty() ? std::string(page_default_icon(pg)) : page_icon[pg];
    lv_obj_set_style_text_font(list_ui.icon[i], list_icon_font(g), 0);
    lv_obj_set_style_text_color(list_ui.icon[i], lv_color_hex(cur ? C_BG : col), 0);
    set_text(list_ui.icon[i], g);
    lv_obj_center(list_ui.icon[i]);
    lv_obj_set_size(list_ui.name[i], cw, lv_font_get_line_height(fonts.f12));  // one line
    lv_obj_set_style_text_color(list_ui.name[i], lv_color_hex(cur ? C_TEXT : C_MUTED), 0);
    set_text(list_ui.name[i], page_name[pg].empty() ? page_default_name(pg) : page_name[pg]);
    show(c, true);
  }
}

inline void list_open() {
  if (list_ui.root == nullptr || current_page == P_SAVER) return;
  if (radar_shown) radar_close();
  list_shown = true;
  render_list();
  show(list_ui.root, true);
  render_dots();
}

inline void list_close() {
  list_shown = false;
  show(list_ui.root, false);
  render_dots();
}

// Called once from the YAML after LVGL has created the page screens.
inline void build_ui() {
  for (int p = 0; p < P_COUNT; p++) {
    lv_obj_t *s = screens[p];
    if (s == nullptr) continue;
    lv_obj_set_scrollable(s, false);
    lv_obj_set_style_bg_color(s, lv_color_hex(C_BG), 0);
    lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(s, lv_color_hex(C_TEXT), 0);
  }
  install_touch_filter();
  build_home();
  build_climate(0);
  build_climate(1);
  build_lights(0);
  build_lights(1);
  build_bed(0);
  build_bed(1);
  build_calendar();
  build_weather();
  build_radar();
  build_energy();
  build_station();
  build_camera();
  build_security();
  build_safety();
  build_saver();
  build_dots();
  build_list();   // above the page dots
  build_alert();  // last: above everything
}

// ------------------------------------------------------------------ Home Assistant state
inline void subscribe(const std::string &entity, const char *attribute, std::function<void(const std::string &)> &&f) {
  if (entity.empty()) return;
  optional<std::string> attr;
  if (attribute != nullptr) attr = std::string(attribute);
  std::function<void(const std::string &)> cb = [entity, f = std::move(f)](const std::string &s) {
    f(s);
    busy_seen(entity);  // Home Assistant answered: stop the spinner on the tapped control
  };
  api::global_api_server->subscribe_home_assistant_state(entity, attr, std::move(cb));
}

inline void subscribe_all() {
  subscribe("sun.sun", nullptr, [](const std::string &s) {
    if (!is_valid_state(s)) return;
    sun_down = s == "below_horizon";
    // sunset/sunrise while the screensaver is showing: change the backlight right away
    if (current_page == P_SAVER && hooks.set_backlight) hooks.set_backlight(saver_brightness());
  });
  night_light_states.assign(night_lights.size(), "");
  for (size_t i = 0; i < night_lights.size(); i++)
    subscribe(night_lights[i], nullptr, [i](const std::string &s) {
      night_light_states[i] = s;
      // a light switched on/off while the screensaver shows at night: adjust right away
      if (current_page == P_SAVER && hooks.set_backlight) hooks.set_backlight(saver_brightness());
    });
  for (int g = 0; g < TILE_GROUPS; g++)
    for (int i = 0; i < TILE_COUNT[g]; i++) {
      Tile &t = tiles[g][i];
      if (!t.used) continue;
      subscribe(t.entity, nullptr, [g, i](const std::string &s) {
        if (!opt_recv(tiles[g][i].state, tiles[g][i].opt, s)) return;
        render_tile(g, i);
        if (g > 0) render_lights_header(g - 1);
      });
      if (t.icon_name.empty())
        subscribe(t.entity, "icon", [g, i](const std::string &s) {
          tiles[g][i].ha_icon = is_valid_state(s) ? s : "";
          render_tile(g, i);
        });
      std::string d = domain_of(t.entity);
      if (d == "light")
        subscribe(t.entity, "brightness", [g, i](const std::string &s) {
          tiles[g][i].brightness = to_f(s);
          render_tile(g, i);
        });
      if (d == "climate")
        subscribe(t.entity, "temperature", [g, i](const std::string &s) {
          tiles[g][i].target = to_f(s);
          render_tile(g, i);
        });
    }
  for (int i = 0; i < 2; i++) {
    Climate &c = clim[i];
    if (!c.used) continue;
    subscribe(c.entity, nullptr, [i](const std::string &s) {
      if (is_valid_state(s) && s != "off") clim[i].last_mode = s;
      if (!opt_recv(clim[i].hvac, clim[i].hvac_opt, s)) return;
      render_climate(i);
    });
    subscribe(c.entity, "temperature", [i](const std::string &s) {
      if (now_ms() < clim[i].pending_until) return;
      clim[i].target = to_f(s);
      render_climate(i);
    });
    subscribe(c.entity, "current_temperature", [i](const std::string &s) {
      clim[i].current = to_f(s);
      render_climate(i);
    });
    subscribe(c.entity, "fan_mode", [i](const std::string &s) {
      clim[i].fan = s;
      render_climate(i);
    });
    subscribe(c.entity, "min_temp", [i](const std::string &s) {
      float v = to_f(s);
      if (!std::isnan(v)) clim[i].min_t = v;
      render_climate(i);
    });
    subscribe(c.entity, "max_temp", [i](const std::string &s) {
      float v = to_f(s);
      if (!std::isnan(v)) clim[i].max_t = v;
      render_climate(i);
    });
    subscribe(c.entity, "target_temp_step", [i](const std::string &s) {
      float v = to_f(s);
      if (!std::isnan(v) && v > 0) clim[i].step = v;
    });
    if (!c.room_entity.empty())
      subscribe(c.room_entity, nullptr, [i](const std::string &s) {
        clim[i].room = to_f(s);
        render_climate(i);
      });
  }
  for (int i = 0; i < 2; i++) {
    Bed &b = bed[i];
    if (!b.used) continue;
    subscribe(b.entity, nullptr, [i](const std::string &s) {
      if (!opt_recv(bed[i].on_s, bed[i].on_opt, s)) return;
      if (now_ms() < bed[i].pending_until) return;
      bed[i].on = s == "on";
      render_bed(i);
    });
    subscribe(b.entity, "brightness", [i](const std::string &s) {
      if (now_ms() < bed[i].pending_until) return;
      bed[i].brightness = to_f(s);
      render_bed(i);
    });
    subscribe(b.entity, "rgb_color", [i](const std::string &s) {
      if (now_ms() < bed[i].pending_until) return;
      int r, g, bb;
      if (parse_rgb(s, r, g, bb)) {
        bed[i].r = r, bed[i].g = g, bed[i].b = bb;
        render_bed(i);
      }
    });
  }
  if (!wx.entity.empty()) {
    subscribe(wx.entity, nullptr, [](const std::string &s) {
      wx.cond = s;
      render_weather();
    });
    struct {
      const char *attr;
      float *dst;
    } fields[] = {{"temperature", &wx.temp}, {"humidity", &wx.humidity}, {"wind_speed", &wx.wind},
                  {"wind_bearing", &wx.bearing}, {"uv_index", &wx.uv}, {"pressure", &wx.pressure}};
    for (auto &f : fields) {
      float *dst = f.dst;
      subscribe(wx.entity, f.attr, [dst](const std::string &s) {
        *dst = to_f(s);
        render_weather();
      });
    }
    subscribe(wx.entity, "wind_speed_unit", [](const std::string &s) {
      if (is_valid_state(s)) wx.wind_unit = s;
      render_weather();
    });
  }
  if (energy.used)
    for (int k = 0; k < E_COUNT; k++)
      subscribe(energy.entity[k], nullptr, [k](const std::string &s) {
        energy.value[k] = to_f(s);
        render_energy();
      });
  if (station.used)
    for (int k = 0; k < S_COUNT; k++)
      subscribe(station.entity[k], nullptr, [k](const std::string &s) {
        station.value[k] = s;
        render_station();
      });
  if (sec.used) {
    subscribe(sec.entity, nullptr, [](const std::string &s) {
      sec.state = s;
      if (!sec.pending.empty() && s == sec.pending) sec.pending.clear(), sec.pending_until = 0;
      render_security();
    });
    for (int i = 0; i < sec.n_sensors; i++) {
      subscribe(sec.sensors[i].entity, nullptr, [i](const std::string &s) {
        sec.sensors[i].state = s;
        render_security();
      });
      if (sec.sensors[i].name.empty())
        subscribe(sec.sensors[i].entity, "friendly_name", [i](const std::string &s) {
          sec.sensors[i].ha_name = is_valid_state(s) ? s : "";
          render_security();
        });
    }
  }
  for (int i = 0; i < safety.n; i++) {
    subscribe(safety.sensors[i].entity, nullptr, [i](const std::string &s) {
      SafeSensor &x = safety.sensors[i];
      bool was = safe_alarm(x.state), now = safe_alarm(s);
      x.state = s;
      if (now && !was) {  // a new alarm: show the alarm screen even if an earlier one was dismissed
        x.dismissed = false;
        x.since = time_hm();
      }
      if (!now) x.dismissed = false, x.since.clear();
      render_safety();
    });
    if (safety.sensors[i].name.empty())
      subscribe(safety.sensors[i].entity, "friendly_name", [i](const std::string &s) {
        safety.sensors[i].ha_name = is_valid_state(s) ? s : "";
        render_safety();
      });
  }
  if (!room.temp_entity.empty())
    subscribe(room.temp_entity, nullptr, [](const std::string &s) {
      room.temp = to_f(s);
      render_room();
    });
  if (!room.hum_entity.empty())
    subscribe(room.hum_entity, nullptr, [](const std::string &s) {
      room.hum = to_f(s);
      render_room();
    });
  for (int k = 0; k < 2; k++) {
    if (cams[k].used)
      subscribe(cams[k].entity, "entity_picture", [k](const std::string &s) { cams[k].picture = s; });
    if (cam_btns[k].used)
      subscribe(cam_btns[k].entity, nullptr, [k](const std::string &s) {
        if (!opt_recv(cam_btns[k].state, cam_btns[k].opt, s)) return;
        render_camera();
      });
  }
}

// ------------------------------------------------------------------ responses from HA actions
// Forecast lines from the response template: "F~Mon|rainy|30|29|0.5~Tue|..."
inline void on_forecast(const std::string &body) {
  auto parts = split(body, '~');
  wx.days.clear();
  for (size_t i = 1; i < parts.size() && wx.days.size() < 5; i++) {
    auto f = split(parts[i], '|');
    if (f.size() < 5) continue;
    Forecast d;
    d.day = f[0];
    d.cond = f[1];
    d.hi = atoi(f[2].c_str());
    d.lo = atoi(f[3].c_str());
    d.mm = strtof(f[4].c_str(), nullptr);
    wx.days.push_back(d);
  }
  render_weather();
}

// Text typed on a phone, made safe for the screen: long dashes and curly quotes become the
// plain ones (the fonts lack them, and LVGL only orders the plain ones correctly inside
// right-to-left text), and Hebrew vowel points and invisible direction marks are left out.
inline std::string clean_text(const std::string &s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    uint8_t c = s[i];
    size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
    uint32_t u = c;
    if (n > 1) {
      u = c & (0xFF >> (n + 1));
      for (size_t k = 1; k < n && i + k < s.size(); k++) u = (u << 6) | ((uint8_t) s[i + k] & 0x3F);
    }
    bool points = u >= 0x591 && u <= 0x5C7 && u != 0x5BE && u != 0x5C0 && u != 0x5C3 && u != 0x5C6;
    bool marks = (u >= 0x200B && u <= 0x200F) || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) ||
                 u == 0xFE0F || u == 0xFEFF;
    if (u >= 0x2010 && u <= 0x2015)
      out += '-';
    else if (u == 0x2018 || u == 0x2019)
      out += '\'';
    else if (u >= 0x201C && u <= 0x201E)
      out += '"';
    else if (u == 0x2026)
      out += "...";
    else if (u == 0xA0)
      out += ' ';
    else if (!points && !marks)
      out += s.substr(i, n);
    i += n;
  }
  return out;
}

// Calendar lines: "E~2026-12-14|14:00|15:00|Title~2026-12-15|AD||Holiday"
inline void on_calendar(const std::string &body) {
  auto parts = split(body, '~');
  events.clear();
  for (size_t i = 1; i < parts.size(); i++) {
    auto f = split(parts[i], '|');
    if (f.size() < 4) continue;
    CalEvent e;
    e.date = f[0];
    e.all_day = f[1] == "AD";
    e.start = e.all_day ? "" : f[1];
    e.end = f[2];
    e.title = f[3];
    for (size_t k = 4; k < f.size(); k++) e.title += "/" + f[k];
    e.title = clean_text(e.title);
    events.push_back(e);
  }
  render_calendar();
}

inline std::string camera_url() {
  const Cam &c = cams[cam_selected];
  if (!c.used || c.picture.empty() || !is_valid_state(c.picture) || ha_url.empty()) return "";
  return ha_url + c.picture + (c.picture.find('?') == std::string::npos ? "?" : "&") + "width=480&height=320";
}

// Called every second from the YAML.
inline void tick() {
  uint32_t now = now_ms();
  busy_tick(now);
  for (int g = 0; g < TILE_GROUPS; g++)
    for (int i = 0; i < TILE_COUNT[g]; i++)
      if (opt_expire(tiles[g][i].state, tiles[g][i].opt, now)) {
        render_tile(g, i);
        if (g > 0) render_lights_header(g - 1);
      }
  for (int i = 0; i < 2; i++) {
    if (opt_expire(clim[i].hvac, clim[i].hvac_opt, now)) render_climate(i);
    if (opt_expire(bed[i].on_s, bed[i].on_opt, now)) {
      bed[i].on = bed[i].on_s == "on";
      render_bed(i);
    }
    if (opt_expire(cam_btns[i].state, cam_btns[i].opt, now)) render_camera();
  }
  if (sec.pending_until != 0 && (int32_t) (now - sec.pending_until) >= 0) {  // HA never confirmed
    sec.pending.clear();
    sec.pending_until = 0;
    render_security();
  }
  if (radar_shown && now - radar.last_fetch >= radar.refresh_ms) radar_fetch(now);
  if (current_page == P_CAMERA && cam_playing && hooks.fetch_camera &&
      (cam_last_fetch == 0 || now - cam_last_fetch >= cam_refresh_ms)) {
    cam_last_fetch = now == 0 ? 1 : now;
    std::string url = camera_url();
    if (!url.empty()) hooks.fetch_camera(url);
  }
  if (saver_after_s > 0 && current_page != P_SAVER && !alert_shown) {
    lv_display_t *d = lv_display_get_default();
    if (d != nullptr && lv_display_get_inactive_time(d) > (uint32_t) saver_after_s * 1000) {
      if (hooks.set_backlight) hooks.set_backlight(saver_brightness());
      go(P_SAVER);
    }
  }
}

inline void on_camera_error() {
  if (!cam_playing || current_page != P_CAMERA || cam_ui.msg == nullptr) return;
  if (lv_obj_is_hidden(cam_ui.img)) {
    set_text(cam_ui.msg, "Camera not available");
    show(cam_ui.msg, true);
  }
}

inline void on_camera_image(const lv_image_dsc_t *dsc) {
  if (cam_ui.img == nullptr || dsc == nullptr) return;
  if (!cam_playing || current_page != P_CAMERA) return;  // a download that finished after STOP
  show(cam_ui.img, true);
  lv_image_set_src(cam_ui.img, (const void *) nullptr);  // force LVGL to re-read the pixels
  lv_image_set_src(cam_ui.img, (const void *) dsc);
  lv_obj_invalidate(cam_ui.img);
  show(cam_ui.msg, false);
}

// ------------------------------------------------------------------ configuration
inline std::string str(JsonVariantConst v, const char *def = "") {
  const char *s = v.as<const char *>();
  return s == nullptr ? def : s;
}

inline void read_tiles(JsonArrayConst arr, int g) {
  int i = 0;
  for (JsonVariantConst t : arr) {
    if (i >= TILE_COUNT[g]) break;
    Tile &tile = tiles[g][i++];
    tile.used = true;
    tile.entity = str(t["entity"]);
    tile.name = str(t["name"], tile.entity.c_str());
    tile.icon_name = str(t["icon"]);
  }
}

// Parses the JSON layout. Returns false (and leaves the defaults) if it isn't valid.
inline bool apply_config(const std::string &text) {
  JsonDocument doc = json::parse_json(text);
  JsonObjectConst root = doc.as<JsonObjectConst>();
  if (root.isNull()) return false;
  JsonArrayConst pages = root["pages"].as<JsonArrayConst>();
  if (pages.isNull()) return false;

  wx.entity = str(root["weather"]);
  calendar_entity = str(root["calendar"]);
  saver_after_s = root["screensaver_after"] | 300;
  greeting_name = str(root["greeting_name"]);
  std::string page_anim = str(root["page_animation"], "fade");
  page_anim_ms = page_anim == "slide" ? 150 : 0;
  page_fade = page_anim != "slide" && page_anim != "none";
  swipe_pct = std::min(95, std::max(20, (int) (root["swipe_distance"] | 70)));
  brightness_day = (root["brightness"] | 100) / 100.0f;
  brightness_saver = (root["screensaver_brightness"] | 30) / 100.0f;
  // between sunset and sunrise; defaults to the day value
  brightness_saver_night = (root["night_screensaver_brightness"] | (int) lroundf(brightness_saver * 100)) / 100.0f;
  // at night while any of these is on; defaults to the daytime screensaver value
  brightness_saver_night_lights =
      (root["night_lights_on_brightness"] | (int) lroundf(brightness_saver * 100)) / 100.0f;
  night_lights.clear();
  for (JsonVariantConst l : root["night_lights"].as<JsonArrayConst>()) {
    std::string e = str(l);
    if (!e.empty()) night_lights.push_back(e);
  }
  JsonObjectConst sj = root["security"].as<JsonObjectConst>();
  if (!sj.isNull()) {
    sec.used = true;
    sec.entity = str(sj["entity"]);
    sec.home_option = str(sj["home_option"], "Home");
    sec.arm_option = str(sj["arm_option"], "Armed Home");
    sec.n_sensors = 0;
    for (JsonVariantConst x : sj["sensors"].as<JsonArrayConst>()) {
      if (sec.n_sensors >= SEC_SENSORS) break;
      SecSensor &ss = sec.sensors[sec.n_sensors++];
      if (x.is<const char *>()) {  // "binary_sensor.x" or {"entity": ..., "name": ...}
        ss.entity = str(x);
      } else {
        ss.entity = str(x["entity"]);
        ss.name = str(x["name"]);
      }
    }
  }
  JsonObjectConst fj = root["safety"].as<JsonObjectConst>();
  if (!fj.isNull()) {  // {"smoke": [...], "leak": [...]}, each "entity" or {"entity", "name"}
    safety.used = true;
    safety.n = 0;
    static const char *const KINDS[2] = {"smoke", "leak"};
    for (int kind = 0; kind < 2; kind++)
      for (JsonVariantConst x : fj[KINDS[kind]].as<JsonArrayConst>()) {
        if (safety.n >= SAFE_SENSORS) break;
        SafeSensor &ss = safety.sensors[safety.n++];
        ss.kind = kind;
        if (x.is<const char *>()) {
          ss.entity = str(x);
        } else {
          ss.entity = str(x["entity"]);
          ss.name = str(x["name"]);
        }
      }
  }
  room.temp_entity = str(root["room_temperature"]);
  room.hum_entity = str(root["room_humidity"]);
  if (!root["rotation"].isNull() && hooks.set_rotation) hooks.set_rotation(root["rotation"] | 90);

  order.clear();
  for (auto &c : page_rgb) c = -1;
  int n_clim = 0, n_lights = 0, n_bed = 0;
  for (JsonVariantConst p : pages) {
    std::string type = str(p["type"]);
    size_t before = order.size();
    if (type == "home") {
      read_tiles(p["tiles"].as<JsonArrayConst>(), 0);
      int n = 0;
      for (int k = 0; k < 8; k++) n += tiles[0][k].used ? 1 : 0;
      layout_home(n);
      order.push_back(P_HOME);
    } else if (type == "climate" && n_clim < 2) {
      Climate &c = clim[n_clim];
      c.used = true;
      c.entity = str(p["entity"]);
      c.name = str(p["name"], "AC");
      c.room_entity = str(p["room_temperature"]);
      order.push_back(P_CLIMATE1 + n_clim++);
    } else if (type == "lights" && n_lights < 2) {
      lights_title[n_lights] = str(p["name"], "Lights");
      read_tiles(p["tiles"].as<JsonArrayConst>(), n_lights + 1);
      order.push_back(P_LIGHTS1 + n_lights++);
    } else if (type == "bedlight" && n_bed < 2) {
      Bed &b = bed[n_bed];
      b.used = true;
      b.entity = str(p["entity"]);
      b.name = str(p["name"], "Bed lights");
      int k = 0;
      for (JsonVariantConst c : p["colors"].as<JsonArrayConst>()) {
        if (k >= 8) break;
        b.colors[k] = parse_hex(c["color"].as<const char *>(), b.colors[k]);
        b.color_names[k] = str(c["name"], b.color_names[k].c_str());
        k++;
      }
      k = 0;
      for (JsonVariantConst c : p["presets"].as<JsonArrayConst>()) {
        if (k >= 2) break;
        b.preset_names[k] = str(c["name"], b.preset_names[k].c_str());
        b.presets_rgb[k] = parse_hex(c["color"].as<const char *>(), b.presets_rgb[k]);
        b.presets_pct[k] = c["brightness"] | b.presets_pct[k];
        k++;
      }
      order.push_back(P_BED1 + n_bed++);
    } else if (type == "calendar") {
      if (!p["entity"].isNull()) calendar_entity = str(p["entity"]);
      order.push_back(P_CALENDAR);
    } else if (type == "weather") {
      if (!p["entity"].isNull()) wx.entity = str(p["entity"]);
      JsonObjectConst r = p["radar"];
      if (!r.isNull()) {
        radar.lat = r["latitude"] | NAN;
        radar.lon = r["longitude"] | NAN;
        radar.used = !std::isnan(radar.lat) && !std::isnan(radar.lon);
        radar.map = str(r["map"]);
        radar.refresh_ms = (uint32_t) std::max(1, (int) (r["refresh_minutes"] | 5)) * 60000u;
        if (!radar.used) ESP_LOGE("bedside", "Weather page \"radar\" needs latitude and longitude");
      }
      order.push_back(P_WEATHER);
    } else if (type == "energy") {
      energy.used = true;
      for (int k = 0; k < E_COUNT; k++) energy.entity[k] = str(p[E_JSON[k]]);
      std::string unit = str(p["power_unit"], "W");
      energy.power_scale = unit == "kW" ? 1.0f : 0.001f;
      energy.battery_charge_negative = p["battery_charge_negative"] | true;
      order.push_back(P_ENERGY);
    } else if (type == "camera") {
      int k = 0;
      for (JsonVariantConst c : p["cameras"].as<JsonArrayConst>()) {
        if (k >= 2) break;
        cams[k].used = true;
        cams[k].entity = str(c["entity"]);
        cams[k].name = str(c["name"], "Camera");
        k++;
      }
      k = 0;
      for (JsonVariantConst c : p["buttons"].as<JsonArrayConst>()) {
        if (k >= 2) break;
        cam_btns[k].used = true;
        cam_btns[k].entity = str(c["entity"]);
        cam_btns[k].name = str(c["name"], "");
        cam_btns[k].icon_name = str(c["icon"]);
        k++;
      }
      cam_refresh_ms = (p["refresh_seconds"] | 5) * 1000;
      order.push_back(P_CAMERA);
    } else if (type == "station") {
      station.used = true;
      station.name = str(p["name"], "Weather station");
      for (int k = 0; k < S_COUNT; k++) station.entity[k] = str(p[S_JSON[k]]);
      station.wind_unit = str(p["wind_unit"], "kn");
      station.pressure_unit = str(p["pressure_unit"], "hPa");
      station.rain_unit = str(p["rain_unit"], "mm");
      order.push_back(P_STATION);
    } else if (type == "security") {
      order.push_back(P_SECURITY);
    } else if (type == "safety") {
      order.push_back(P_SAFETY);
    }
    if (order.size() > before) {  // name and icon in the screen list
      int pg = order.back();
      std::string nm = str(p["name"], page_default_name(pg));
      page_name[pg] = str(p["short_name"], nm.c_str());  // optional shorter name for the list
      page_icon[pg] = icon(str(p["icon"]), page_default_icon(pg));
      const char *col = p["color"].as<const char *>();
      page_rgb[pg] = col != nullptr && col[0] == '#' && strlen(col) == 7 ? (int64_t) parse_hex(col, 0) : -1;
    }
  }
  if (order.empty()) order.push_back(P_HOME);
  // preset labels are only known now
  for (int i = 0; i < 2; i++)
    for (int k = 0; k < 2; k++) {
      std::string t = bed[i].preset_names[k] + fmt(" %d%%", bed[i].presets_pct[k]);
      set_text(bed[i].preset_lbl[k], t);
      for (int s = 0; s < 8; s++) {
        lv_obj_set_style_bg_color(bed[i].swatch[s], lv_color_hex(bed[i].colors[s]), 0);
        set_text(bed[i].swatch_lbl[s], bed[i].color_names[s]);
      }
    }
  config_loaded = true;
  render_list();
  return true;
}

// ------------------------------------------------------------------ flash cache
static const size_t CFG_MAX = 7900;
struct CfgBlob {
  uint32_t len;
  char data[CFG_MAX];
};
inline CfgBlob *blob = nullptr;
inline ESPPreferenceObject pref;
inline std::string cached;

inline void load_cached() {
  blob = new CfgBlob();
  pref = global_preferences->make_preference<CfgBlob>(fnv1_hash("bedside_cfg_v1"));
  if (pref.load(blob) && blob->len > 0 && blob->len <= CFG_MAX) cached.assign(blob->data, blob->len);
}

// Called with the downloaded JSON. Returns true if it differs from the cached copy and was
// stored, in which case the YAML reboots so the new entities get subscribed.
inline bool store_if_changed(const std::string &body) {
  if (body.empty()) return false;
  if (body.size() > CFG_MAX) {
    ESP_LOGE("bedside", "Config is %u bytes, the limit is %u", (unsigned) body.size(), (unsigned) CFG_MAX);
    set_text(status_lbl, "Config file is too large");
    return false;
  }
  if (body == cached) return false;
  {
    JsonDocument doc = json::parse_json(body);
    if (doc.as<JsonObjectConst>()["pages"].isNull()) {
      ESP_LOGE("bedside", "Downloaded config is not valid JSON with a \"pages\" list");
      set_text(status_lbl, "Config file is not valid JSON");
      return false;
    }
  }
  blob->len = body.size();
  memcpy(blob->data, body.data(), body.size());
  pref.save(blob);
  global_preferences->sync();
  cached = body;
  ESP_LOGI("bedside", "New config stored (%u bytes), restarting", (unsigned) body.size());
  return true;
}

// Everything that has to happen at boot, before Home Assistant connects.
inline void boot(const std::string &config_url) {
  build_ui();
  load_cached();
  if (!cached.empty() && apply_config(cached)) {
    subscribe_all();
    set_text(status_lbl, "");
  } else {
    set_text(status_lbl, "Waiting for config:\n" + config_url);
    lv_label_set_long_mode(status_lbl, LV_LABEL_LONG_MODE_WRAP);
  }
  render_all();
  go_now(order[0], 0);
}

}  // namespace bs
