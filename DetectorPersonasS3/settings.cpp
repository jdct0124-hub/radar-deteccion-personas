#include "settings.h"
#include "config.h"
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {

const char* NVS_NS = "pdetector";

Settings          g_settings;
SemaphoreHandle_t g_mutex = nullptr;

Settings defaults() {
  Settings s = {};
  strlcpy(s.cameraUrl, DEFAULT_CAMERA_URL, sizeof(s.cameraUrl));
  s.intervalMs   = DEFAULT_INTERVAL_MS;
  s.thresholdPct = DEFAULT_THRESHOLD;
  s.enabled      = DEFAULT_ENABLED;
  return s;
}

void persist(const Settings& s) {
  Preferences p;
  if (!p.begin(NVS_NS, false)) {
    Serial.println("[cfg] ERROR: no se pudo abrir NVS para escribir");
    return;
  }
  p.putString("url", s.cameraUrl);
  p.putUInt("interval", s.intervalMs);
  p.putUChar("thr", s.thresholdPct);
  p.putBool("enabled", s.enabled);
  p.end();
}

Settings load() {
  Settings s = defaults();
  Preferences p;
  if (!p.begin(NVS_NS, true)) return s;   // primera vez: no existe el namespace
  String url = p.getString("url", s.cameraUrl);
  strlcpy(s.cameraUrl, url.c_str(), sizeof(s.cameraUrl));
  s.intervalMs   = p.getUInt("interval", s.intervalMs);
  s.thresholdPct = p.getUChar("thr", s.thresholdPct);
  s.enabled      = p.getBool("enabled", s.enabled);
  p.end();
  if (!settingsValidate(s)) s = defaults();  // NVS corrupto o de otra version
  return s;
}

}  // namespace

void settingsBegin() {
  if (!g_mutex) g_mutex = xSemaphoreCreateMutex();
  g_settings = load();
  Serial.printf("[cfg] camara=%s  intervalo=%lu ms  umbral=%u%%  deteccion=%s\n",
                g_settings.cameraUrl, (unsigned long)g_settings.intervalMs,
                g_settings.thresholdPct, g_settings.enabled ? "ON" : "OFF");
}

Settings settingsGet() {
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  Settings copy = g_settings;
  xSemaphoreGive(g_mutex);
  return copy;
}

bool settingsValidate(const Settings& s, String* err) {
  if (strncmp(s.cameraUrl, "http://", 7) != 0) {
    if (err) *err = "La URL debe empezar por http:// (HTTPS no soportado)";
    return false;
  }
  if (strlen(s.cameraUrl) < 10) {
    if (err) *err = "URL demasiado corta";
    return false;
  }
  if (s.intervalMs < MIN_INTERVAL_MS || s.intervalMs > MAX_INTERVAL_MS) {
    if (err) *err = "Intervalo fuera de rango (" + String(MIN_INTERVAL_MS) + "-" +
                    String(MAX_INTERVAL_MS) + " ms)";
    return false;
  }
  if (s.thresholdPct > 100) {
    if (err) *err = "Umbral fuera de rango (0-100)";
    return false;
  }
  return true;
}

bool settingsApply(const Settings& next, String* err) {
  if (!settingsValidate(next, err)) return false;
  xSemaphoreTake(g_mutex, portMAX_DELAY);
  g_settings = next;
  xSemaphoreGive(g_mutex);
  persist(next);
  Serial.printf("[cfg] actualizado: camara=%s intervalo=%lu umbral=%u%% deteccion=%s\n",
                next.cameraUrl, (unsigned long)next.intervalMs, next.thresholdPct,
                next.enabled ? "ON" : "OFF");
  return true;
}
