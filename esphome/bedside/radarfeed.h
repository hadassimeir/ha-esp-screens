// Bedside screen: rain radar picture for the panel over the Weather page.
//
// The picture is RainViewer's latest radar image laid over a fixed base map:
//  1. the base map: a PNG from Home Assistant (made once with dev/radar_map.py), centred on
//     the same point as the radar. It is decoded once and kept.
//  2. https://api.rainviewer.com/public/weather-maps.json names the newest radar frame.
//  3. that frame as one 512 x 512 PNG centred on the point (zoom 7 at 512 px tiles, the most
//     the free API gives). Its rain pixels are blended onto a copy of the base map.
// Like camfeed.h, the downloads and decoding run in a FreeRTOS task on the other core so the
// screen never freezes; the main loop only picks up finished pictures (radarfeed::poll).
//
// The decode/blend functions at the top have no ESP-IDF code, so dev/sim_radar.cpp tests
// them on a PC with real files.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>

#include <pngle.h>

namespace radarfeed {

static const int VW = 444, VH = 226;  // the map area in the panel
static const uint16_t SEA565 = ((0x12 >> 3) << 11) | ((0x18 >> 2) << 5) | (0x20 >> 3);  // #121820

// ---------------------------------------------------------------- decoding (portable)
inline void fill_sea(uint16_t *dst) {
  for (int i = 0; i < VW * VH; i++) dst[i] = SEA565;
}

struct PngCtx {
  uint16_t *dst;
  bool blend;  // false: copy (base map), true: lay over what is there (radar)
  int ox = 0, oy = 0;  // where the image's top-left lands in the VW x VH view (negative: cropped)
  bool sized = false;
};

inline void png_init(pngle_t *p, uint32_t w, uint32_t h) {
  PngCtx *c = (PngCtx *) pngle_get_user_data(p);
  c->ox = (VW - (int) w) / 2;
  c->oy = (VH - (int) h) / 2;
  c->sized = true;
}

inline void png_draw(pngle_t *p, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t rgba[4]) {
  PngCtx *c = (PngCtx *) pngle_get_user_data(p);
  uint32_t a = c->blend ? rgba[3] : 255;
  if (a == 0) return;
  for (uint32_t yy = 0; yy < h; yy++) {
    int ty = c->oy + (int) (y + yy);
    if (ty < 0 || ty >= VH) continue;
    for (uint32_t xx = 0; xx < w; xx++) {
      int tx = c->ox + (int) (x + xx);
      if (tx < 0 || tx >= VW) continue;
      uint16_t &px = c->dst[ty * VW + tx];
      uint32_t br = (px >> 11) << 3, bg = ((px >> 5) & 0x3F) << 2, bb = (px & 0x1F) << 3;
      uint32_t r = (rgba[0] * a + br * (255 - a)) / 255;
      uint32_t g = (rgba[1] * a + bg * (255 - a)) / 255;
      uint32_t b = (rgba[2] * a + bb * (255 - a)) / 255;
      px = (uint16_t) (((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
    }
  }
}

// Draws a PNG into dst (VW x VH, RGB565), its centre on the view's centre. blend: lay it
// over dst by its transparency (the radar); otherwise copy it (the base map).
inline bool draw_png(const uint8_t *png, int len, uint16_t *dst, bool blend) {
  pngle_t *p = pngle_new();
  if (p == nullptr) return false;
  PngCtx ctx{dst, blend};
  pngle_set_user_data(p, &ctx);
  pngle_set_init_callback(p, png_init);
  pngle_set_draw_callback(p, png_draw);
  int off = 0;
  bool ok = true;
  while (off < len) {
    int n = pngle_feed(p, png + off, len - off);
    if (n < 0) { ok = false; break; }
    if (n == 0) break;
    off += n;
  }
  pngle_destroy(p);
  return ok && ctx.sized;
}

inline bool decode_base(const uint8_t *png, int len, uint16_t *dst) {
  fill_sea(dst);
  return draw_png(png, len, dst, false);
}
inline bool blend_radar(const uint8_t *png, int len, uint16_t *dst) { return draw_png(png, len, dst, true); }

// Picks the newest radar frame from weather-maps.json: "host", "radar.past[last]".
inline bool parse_maps(const std::string &text, std::string &host, std::string &path, uint32_t &when) {
  JsonDocument doc;
  if (deserializeJson(doc, text)) return false;
  JsonArrayConst past = doc["radar"]["past"].as<JsonArrayConst>();
  if (past.isNull() || past.size() == 0) return false;
  JsonObjectConst last = past[past.size() - 1];
  const char *h = doc["host"] | "https://tilecache.rainviewer.com";
  const char *p = last["path"] | "";
  if (*p == 0) return false;
  host = h;
  path = p;
  when = last["time"] | 0u;
  return true;
}

inline std::string radar_url(const std::string &host, const std::string &path, double lat, double lon) {
  char b[96];
  // 512 px, zoom 7, centred on lat/lon, colour scheme 2 (Universal Blue: the only one left
  // in the free API), smoothed, snow in its own colours
  snprintf(b, sizeof(b), "/512/7/%.4f/%.4f/2/1_1.png", lat, lon);
  return host + path + b;
}

}  // namespace radarfeed

#ifdef ESP_PLATFORM
#include <atomic>

#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

namespace radarfeed {

static const char *const TAG = "radar";
static const int MAX_FILE = 256 * 1024;
// Plain http first: RainViewer serves it, and it needs no TLS session. A TLS handshake wants
// ~40 KB of contiguous internal RAM, which after some hours of LVGL, the camera and the HA API
// is often no longer there; the downloads then failed for good and the panel kept showing the
// last picture it got. https stays as the fallback.
static const char *const MAPS_URL = "http://api.rainviewer.com/public/weather-maps.json";

enum Status { IDLE = 0, LOADING, OK, ERROR };

struct Feed {
  SemaphoreHandle_t lock = nullptr;  // guards map_url, lat, lon
  std::string map_url;
  double lat = 0, lon = 0;
  std::string base_loaded;  // map_url the base buffer holds
  TaskHandle_t task = nullptr;
  uint8_t *buf = nullptr;
  uint16_t *base = nullptr;
  uint16_t *px[2] = {nullptr, nullptr};
  int front = 0;
  std::atomic<int> ready{-1};
  std::atomic<int> status{IDLE};
  std::atomic<uint32_t> when{0};  // unix time of the frame in px[ready]
  lv_image_dsc_t dsc[2]{};
};
inline Feed feed;

// Downloads url into feed.buf. Returns the size, or -1. https works without a certificate
// check (http_request: verify_ssl: false turns that on for the whole firmware).
inline int download_once(const std::string &url) {
  esp_http_client_config_t cfg = {};
  cfg.url = url.c_str();
  cfg.timeout_ms = 15000;
  cfg.buffer_size = 2048;
  cfg.buffer_size_tx = 1024;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (c == nullptr) return -1;
  int len = -1;
  if (esp_http_client_open(c, 0) == ESP_OK) {
    esp_http_client_fetch_headers(c);
    int status = esp_http_client_get_status_code(c);
    if (status == 200) {
      len = 0;
      while (len < MAX_FILE) {
        int r = esp_http_client_read(c, (char *) feed.buf + len, MAX_FILE - len);
        if (r <= 0) break;
        len += r;
      }
    } else {
      ESP_LOGW(TAG, "HTTP %d from %s", status, url.c_str());
    }
  } else {
    ESP_LOGW(TAG, "could not connect to %s", url.c_str());
  }
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
  return len;
}

// RainViewer URLs go over plain http, and only if that fails over https.
inline int download(const std::string &url) {
  if (url.rfind("https://", 0) == 0 && url.find(".rainviewer.com/") != std::string::npos) {
    int len = download_once("http://" + url.substr(8));
    if (len > 0) return len;
  }
  int len = download_once(url);
  if (len <= 0 && url.rfind("https://", 0) == 0)
    ESP_LOGW(TAG, "https failed; largest free internal RAM block %u bytes",
             (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  if (len <= 0 && url.rfind("http://", 0) == 0 && url.find(".rainviewer.com/") != std::string::npos)
    len = download_once("https://" + url.substr(7));
  return len;
}

inline void task_main(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    xSemaphoreTake(feed.lock, portMAX_DELAY);
    std::string map_url = feed.map_url;
    double lat = feed.lat, lon = feed.lon;
    xSemaphoreGive(feed.lock);
    feed.status = LOADING;
    if (feed.base_loaded != map_url) {  // the base map: once (until the JSON names another)
      bool ok = false;
      if (!map_url.empty()) {
        int len = download(map_url);
        ok = len > 0 && decode_base(feed.buf, len, feed.base);
        if (!ok) ESP_LOGW(TAG, "base map %s did not load", map_url.c_str());
      }
      if (!ok) fill_sea(feed.base);  // rain on a plain background; tried again next time
      else feed.base_loaded = map_url;
    }
    int len = download(MAPS_URL);
    std::string host, path;
    uint32_t when = 0;
    if (len <= 0 || !parse_maps(std::string((const char *) feed.buf, len), host, path, when)) {
      ESP_LOGW(TAG, "no radar frame list");
      feed.status = ERROR;
      continue;
    }
    len = download(radar_url(host, path, lat, lon));
    if (len <= 0) {
      ESP_LOGW(TAG, "radar frame did not download");
      feed.status = ERROR;
      continue;
    }
    while (feed.ready.load() >= 0) vTaskDelay(pdMS_TO_TICKS(20));  // spare buffer still unseen
    int back = 1 - feed.front;
    memcpy(feed.px[back], feed.base, VW * VH * 2);
    if (!blend_radar(feed.buf, len, feed.px[back])) {
      ESP_LOGW(TAG, "radar image is not a PNG (%d bytes)", len);
      feed.status = ERROR;
      continue;
    }
    feed.when = when;
    feed.ready = back;
    feed.status = OK;
  }
}

inline bool start() {
  if (feed.task != nullptr) return true;
  feed.buf = (uint8_t *) heap_caps_malloc(MAX_FILE, MALLOC_CAP_SPIRAM);
  feed.base = (uint16_t *) heap_caps_malloc(VW * VH * 2, MALLOC_CAP_SPIRAM);
  feed.px[0] = (uint16_t *) heap_caps_malloc(VW * VH * 2, MALLOC_CAP_SPIRAM);
  feed.px[1] = (uint16_t *) heap_caps_malloc(VW * VH * 2, MALLOC_CAP_SPIRAM);
  feed.lock = xSemaphoreCreateMutex();
  if (!feed.buf || !feed.base || !feed.px[0] || !feed.px[1] || !feed.lock) {
    ESP_LOGE(TAG, "out of memory");
    return false;
  }
  for (int i = 0; i < 2; i++) {
    lv_image_dsc_t &d = feed.dsc[i];
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_RGB565;
    d.header.w = VW;
    d.header.h = VH;
    d.header.stride = VW * 2;
    d.data_size = VW * VH * 2;
    d.data = (const uint8_t *) feed.px[i];
  }
  // core 0, low priority; TLS needs a bigger stack than the camera feed
  return xTaskCreatePinnedToCore(task_main, "radar", 16384, nullptr, 2, &feed.task, 0) == pdPASS;
}

// Ask for a fresh picture. map_url: full URL of the base map PNG ("" = none).
inline void request(const std::string &map_url, double lat, double lon) {
  if (!start()) return;
  feed.status = LOADING;
  xSemaphoreTake(feed.lock, portMAX_DELAY);
  feed.map_url = map_url;
  feed.lat = lat;
  feed.lon = lon;
  xSemaphoreGive(feed.lock);
  xTaskNotifyGive(feed.task);
}

// Main loop: a new picture to show, or nullptr. when = the radar frame's unix time.
inline const lv_image_dsc_t *poll(uint32_t &when) {
  int r = feed.ready.load();
  if (r < 0) return nullptr;
  feed.front = r;
  when = feed.when.load();
  feed.ready = -1;
  return &feed.dsc[r];
}

inline bool failed() { return feed.status.load() == ERROR; }

}  // namespace radarfeed
#endif  // ESP_PLATFORM
