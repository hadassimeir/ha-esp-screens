// Bedside screen: camera feed that downloads and decodes in the background.
//
// ESPHome's online_image downloads on the main loop, so while Home Assistant prepares a
// camera snapshot (often 1-3 s) the whole screen freezes. Here a separate FreeRTOS task on
// the other CPU core does the HTTP request and the JPEG decode into a spare frame buffer;
// the main loop only swaps finished frames in (camfeed::poll, called every 100 ms).
#pragma once

#include <atomic>
#include <cstring>
#include <string>

#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <JPEGDEC.h>

namespace camfeed {

static const char *const TAG = "camfeed";
static const int W = 480, H = 320;
static const int MAX_JPEG = 256 * 1024;

enum Status { IDLE = 0, LOADING, OK, ERROR };

struct Feed {
  SemaphoreHandle_t lock = nullptr;  // guards url
  std::string url;
  TaskHandle_t task = nullptr;
  uint8_t *jpg = nullptr;
  uint16_t *px[2] = {nullptr, nullptr};
  JPEGDEC *dec = nullptr;
  int front = 0;                       // buffer on screen (main loop only changes it)
  std::atomic<int> ready{-1};          // buffer decoded and waiting to be shown
  std::atomic<int> status{IDLE};
  std::atomic<uint32_t> generation{0}; // bumped by cancel(): drops frames that were in flight
  lv_image_dsc_t dsc[2]{};  // one per buffer, so LVGL sees a new source each frame
};
inline Feed feed;

struct DrawCtx {
  uint16_t *dst;
  int ox, oy;
};

inline int draw_cb(JPEGDRAW *d) {
  DrawCtx *c = (DrawCtx *) d->pUser;
  int w = d->iWidthUsed > 0 ? d->iWidthUsed : d->iWidth;
  for (int row = 0; row < d->iHeight; row++) {
    int y = c->oy + d->y + row;
    if (y < 0 || y >= H) continue;
    int x0 = c->ox + d->x, n = w, skip = 0;
    if (x0 < 0) { skip = -x0; x0 = 0; n -= skip; }
    if (x0 + n > W) n = W - x0;
    if (n <= 0) continue;
    memcpy(c->dst + y * W + x0, d->pPixels + row * d->iWidth + skip, n * 2);
  }
  return 1;
}

// Downloads url into feed.jpg. Returns the size, or -1.
inline int download(const std::string &url) {
  esp_http_client_config_t cfg = {};
  cfg.url = url.c_str();
  cfg.timeout_ms = 10000;
  cfg.buffer_size = 2048;
  esp_http_client_handle_t c = esp_http_client_init(&cfg);
  if (c == nullptr) return -1;
  int len = -1;
  if (esp_http_client_open(c, 0) == ESP_OK) {
    esp_http_client_fetch_headers(c);
    int status = esp_http_client_get_status_code(c);
    if (status == 200) {
      len = 0;
      while (len < MAX_JPEG) {
        int r = esp_http_client_read(c, (char *) feed.jpg + len, MAX_JPEG - len);
        if (r <= 0) break;
        len += r;
      }
    } else {
      ESP_LOGW(TAG, "HTTP %d", status);
    }
  } else {
    ESP_LOGW(TAG, "connection failed");
  }
  esp_http_client_close(c);
  esp_http_client_cleanup(c);
  return len;
}

inline bool decode(int len, int into) {
  JPEGDEC &j = *feed.dec;
  if (!j.openRAM(feed.jpg, len, draw_cb)) {
    ESP_LOGW(TAG, "not a JPEG (%d bytes)", len);
    return false;
  }
  int iw = j.getWidth(), ih = j.getHeight();
  int scale = 0, div = 1;
  if (iw >= W * 8 || ih >= H * 8) { scale = JPEG_SCALE_EIGHTH; div = 8; }
  else if (iw >= W * 4 || ih >= H * 4) { scale = JPEG_SCALE_QUARTER; div = 4; }
  else if (iw >= W * 2 || ih >= H * 2) { scale = JPEG_SCALE_HALF; div = 2; }
  DrawCtx ctx{feed.px[into], (W - iw / div) / 2, (H - ih / div) / 2};
  memset(feed.px[into], 0, W * H * 2);
  j.setUserPointer(&ctx);
  j.setPixelType(RGB565_LITTLE_ENDIAN);
  int ok = j.decode(0, 0, scale);
  j.close();
  return ok != 0;
}

inline void task_main(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    uint32_t gen = feed.generation.load();
    xSemaphoreTake(feed.lock, portMAX_DELAY);
    std::string url = feed.url;
    xSemaphoreGive(feed.lock);
    if (url.empty()) continue;
    feed.status = LOADING;
    int len = download(url);
    if (len <= 0) {
      feed.status = ERROR;
      continue;
    }
    // wait until the main loop has shown the previous frame, so the spare buffer is free
    while (feed.ready.load() >= 0) vTaskDelay(pdMS_TO_TICKS(20));
    int back = 1 - feed.front;
    bool ok = decode(len, back);
    if (gen != feed.generation.load()) continue;  // stopped meanwhile: drop it
    if (ok) {
      feed.ready = back;
      feed.status = OK;
    } else {
      feed.status = ERROR;
    }
  }
}

inline bool start() {
  if (feed.task != nullptr) return true;
  feed.jpg = (uint8_t *) heap_caps_malloc(MAX_JPEG, MALLOC_CAP_SPIRAM);
  feed.px[0] = (uint16_t *) heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM);
  feed.px[1] = (uint16_t *) heap_caps_malloc(W * H * 2, MALLOC_CAP_SPIRAM);
  void *mem = heap_caps_malloc(sizeof(JPEGDEC), MALLOC_CAP_SPIRAM);
  feed.lock = xSemaphoreCreateMutex();
  if (!feed.jpg || !feed.px[0] || !feed.px[1] || !mem || !feed.lock) {
    ESP_LOGE(TAG, "out of memory");
    return false;
  }
  feed.dec = new (mem) JPEGDEC();
  for (int i = 0; i < 2; i++) {
    lv_image_dsc_t &d = feed.dsc[i];
    d.header.magic = LV_IMAGE_HEADER_MAGIC;
    d.header.cf = LV_COLOR_FORMAT_RGB565;
    d.header.w = W;
    d.header.h = H;
    d.header.stride = W * 2;
    d.data_size = W * H * 2;
    d.data = (const uint8_t *) feed.px[i];
  }
  // core 0, low priority: the ESPHome loop and LVGL run on core 1
  return xTaskCreatePinnedToCore(task_main, "camfeed", 12288, nullptr, 2, &feed.task, 0) == pdPASS;
}

// Ask for one frame from url. Requests made while one is loading are merged into one more.
inline void request(const std::string &url) {
  if (!start()) return;
  feed.status = LOADING;
  xSemaphoreTake(feed.lock, portMAX_DELAY);
  feed.url = url;
  xSemaphoreGive(feed.lock);
  xTaskNotifyGive(feed.task);
}

// Forget frames that are still on their way (called on STOP / leaving the page).
inline void cancel() {
  feed.generation++;
  if (feed.ready.load() >= 0) feed.ready = -1;
}

// Main loop: returns a new frame to show, or nullptr.
inline const lv_image_dsc_t *poll() {
  int r = feed.ready.load();
  if (r < 0) return nullptr;
  feed.front = r;
  feed.ready = -1;
  return &feed.dsc[r];
}

inline bool failed() { return feed.status.load() == ERROR; }

}  // namespace camfeed
