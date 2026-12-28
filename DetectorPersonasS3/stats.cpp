#include "stats.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
Stats             g_stats = {};
SemaphoreHandle_t g_mutex = nullptr;
volatile bool     g_resetRequested = false;
}  // namespace

void statsBegin() {
  if (!g_mutex) g_mutex = xSemaphoreCreateMutex();
  Stats s = {};
  strlcpy(s.cameraError, "sin conectar", sizeof(s.cameraError));
  statsPublish(s);
}

Stats statsGet() {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  Stats copy = g_stats;
  xSemaphoreGive(g_mutex);
  return copy;
}

void statsPublish(const Stats& s) {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_stats = s;
  xSemaphoreGive(g_mutex);
}

void statsResetCounters() { g_resetRequested = true; }

bool statsTakeResetRequest() {
  if (!g_resetRequested) return false;
  g_resetRequested = false;
  return true;
}
