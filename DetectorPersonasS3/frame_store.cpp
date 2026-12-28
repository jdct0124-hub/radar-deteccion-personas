#include "frame_store.h"
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
uint8_t*          g_jpeg = nullptr;
size_t            g_jpegCap = 0, g_jpegLen = 0;
uint8_t           g_gray[96 * 96];
size_t            g_grayLen = 0;
SemaphoreHandle_t g_mutex = nullptr;
}  // namespace

bool frameStoreBegin(size_t maxJpegBytes) {
  if (!g_mutex) g_mutex = xSemaphoreCreateMutex();
  g_jpegCap = maxJpegBytes;
  g_jpeg = (uint8_t*)heap_caps_malloc(g_jpegCap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!g_jpeg) g_jpeg = (uint8_t*)heap_caps_malloc(g_jpegCap, MALLOC_CAP_8BIT);
  return g_jpeg != nullptr;
}

void frameStoreSetJpeg(const uint8_t* data, size_t len) {
  if (!g_jpeg || len > g_jpegCap) return;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  memcpy(g_jpeg, data, len);
  g_jpegLen = len;
  xSemaphoreGive(g_mutex);
}

void frameStoreSetGray96(const uint8_t* gray, size_t len) {
  if (len > sizeof(g_gray)) return;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  memcpy(g_gray, gray, len);
  g_grayLen = len;
  xSemaphoreGive(g_mutex);
}

size_t frameStoreCopyJpeg(uint8_t* dst, size_t cap) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  size_t n = min(g_jpegLen, cap);
  if (n) memcpy(dst, g_jpeg, n);
  xSemaphoreGive(g_mutex);
  return n;
}

size_t frameStoreCopyGray96(uint8_t* dst, size_t cap) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  size_t n = min(g_grayLen, cap);
  if (n) memcpy(dst, g_gray, n);
  xSemaphoreGive(g_mutex);
  return n;
}
