#include "web_ui.h"
#include "web_page.h"
#include "config.h"
#include "settings.h"
#include "stats.h"
#include "frame_store.h"
#include <WiFi.h>
#include <WebServer.h>
#include <esp_heap_caps.h>

namespace {

WebServer* g_server = nullptr;

// Escapa comillas, barras y controles para incrustar texto en JSON.
String jsonEscape(const char* s) {
  String out;
  out.reserve(strlen(s) + 8);
  for (; *s; s++) {
    switch (*s) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': break;
      default:
        if ((uint8_t)*s < 0x20) break;
        out += *s;
    }
  }
  return out;
}

String buildStatusJson() {
  Stats    st = statsGet();
  Settings cf = settingsGet();
  bool wifiOk = WiFi.status() == WL_CONNECTED;
  long lastAgo = st.lastDetectionMs ? (long)(millis() - st.lastDetectionMs) : -1;

  String j;
  j.reserve(1200);
  j += "{\"uptime\":" + String(millis() / 1000);
  j += ",\"wifi\":{\"connected\":" + String(wifiOk ? "true" : "false");
  j += ",\"ssid\":\"" + jsonEscape(WiFi.SSID().c_str()) + "\"";
  j += ",\"ip\":\"" + WiFi.localIP().toString() + "\"";
  j += ",\"rssi\":" + String(wifiOk ? WiFi.RSSI() : 0) + "}";
  j += ",\"camera\":{\"ok\":" + String(st.cameraOk ? "true" : "false");
  j += ",\"error\":\"" + jsonEscape(st.cameraError) + "\"";
  j += ",\"contentType\":\"" + jsonEscape(st.cameraContentType) + "\"";
  j += ",\"width\":" + String(st.jpegWidth) + ",\"height\":" + String(st.jpegHeight);
  j += ",\"bytes\":" + String(st.jpegBytes);
  j += ",\"framesOk\":" + String(st.framesOk) + ",\"framesFailed\":" + String(st.framesFailed) + "}";
  j += ",\"perf\":{\"fps\":" + String(st.fps, 2);
  j += ",\"fetchMs\":" + String(st.fetchMs) + ",\"decodeMs\":" + String(st.decodeMs);
  j += ",\"inferMs\":" + String(st.inferMs) + ",\"pipelineMs\":" + String(st.pipelineMs) + "}";
  j += ",\"detection\":{\"person\":" + String(st.personDetected ? "true" : "false");
  j += ",\"personPct\":" + String(st.personPct) + ",\"noPersonPct\":" + String(st.noPersonPct);
  j += ",\"events\":" + String(st.detections) + ",\"personFrames\":" + String(st.personFrames);
  j += ",\"inferences\":" + String(st.inferences) + ",\"lastAgoMs\":" + String(lastAgo) + "}";
  j += ",\"mem\":{\"heapFree\":" + String(st.heapFree) + ",\"heapMinFree\":" + String(st.heapMinFree);
  j += ",\"psramFree\":" + String(st.psramFree) + ",\"psramTotal\":" + String(st.psramTotal);
  j += ",\"arenaUsed\":" + String(st.arenaUsed) + ",\"arenaSize\":" + String(st.arenaSize);
  j += ",\"arenaInPsram\":" + String(st.arenaInPsram ? "true" : "false") + "}";
  j += ",\"settings\":{\"url\":\"" + jsonEscape(cf.cameraUrl) + "\"";
  j += ",\"interval\":" + String(cf.intervalMs) + ",\"threshold\":" + String(cf.thresholdPct);
  j += ",\"enabled\":" + String(cf.enabled ? "true" : "false") + "}}";
  return j;
}

void handleRoot() {
  g_server->sendHeader("Cache-Control", "no-store");
  g_server->send_P(200, "text/html; charset=utf-8", INDEX_HTML);
}

void handleStatus() {
  g_server->sendHeader("Cache-Control", "no-store");
  g_server->send(200, "application/json", buildStatusJson());
}

void handleConfig() {
  Settings next = settingsGet();
  if (g_server->hasArg("url")) {
    strlcpy(next.cameraUrl, g_server->arg("url").c_str(), sizeof(next.cameraUrl));
  }
  if (g_server->hasArg("interval")) next.intervalMs = g_server->arg("interval").toInt();
  if (g_server->hasArg("threshold")) next.thresholdPct = constrain(g_server->arg("threshold").toInt(), 0, 255);
  if (g_server->hasArg("enabled")) {
    String e = g_server->arg("enabled");
    next.enabled = (e == "1" || e == "true" || e == "on");
  }
  String err;
  if (!settingsApply(next, &err)) {
    g_server->send(400, "application/json", "{\"ok\":false,\"error\":\"" + jsonEscape(err.c_str()) + "\"}");
    return;
  }
  g_server->send(200, "application/json", "{\"ok\":true}");
}

void handleReset() {
  statsResetCounters();
  g_server->send(200, "application/json", "{\"ok\":true}");
}

void handleFrame() {
  uint8_t* tmp = (uint8_t*)heap_caps_malloc(MAX_JPEG_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!tmp) {
    g_server->send(503, "text/plain", "sin memoria");
    return;
  }
  size_t n = frameStoreCopyJpeg(tmp, MAX_JPEG_BYTES);
  if (n == 0) {
    g_server->send(404, "text/plain", "todavia no hay frame");
  } else {
    g_server->sendHeader("Cache-Control", "no-store");
    g_server->setContentLength(n);
    g_server->send(200, "image/jpeg", "");
    g_server->client().write(tmp, n);
  }
  free(tmp);
}

// BMP de 8 bits con paleta de grises (el navegador no muestra PGM).
void handleModelInput() {
  constexpr int W = 96, H = 96;
  constexpr int HEADER = 14 + 40 + 256 * 4;
  constexpr int SIZE = HEADER + W * H;
  // Todo en heap: la pila de loop() es de 8 KB y la imagen ya ocupa 9 KB.
  uint8_t* bmp = (uint8_t*)malloc(SIZE);
  if (!bmp) {
    g_server->send(503, "text/plain", "sin memoria");
    return;
  }
  uint8_t* gray = bmp + HEADER;   // se rellena bottom-up despues; usamos el final como temporal
  if (frameStoreCopyGray96(gray, W * H) != (size_t)(W * H)) {
    free(bmp);
    g_server->send(404, "text/plain", "todavia no hay frame");
    return;
  }
  memset(bmp, 0, HEADER);
  auto put32 = [&](int off, uint32_t v) { memcpy(bmp + off, &v, 4); };
  auto put16 = [&](int off, uint16_t v) { memcpy(bmp + off, &v, 2); };
  bmp[0] = 'B'; bmp[1] = 'M';
  put32(2, SIZE); put32(10, HEADER);
  put32(14, 40); put32(18, W); put32(22, H); put16(26, 1); put16(28, 8);
  put32(34, W * H); put32(46, 256);
  for (int i = 0; i < 256; i++) { bmp[54 + i * 4] = bmp[55 + i * 4] = bmp[56 + i * 4] = i; }
  // BMP guarda las filas de abajo arriba: invertir en sitio intercambiando filas.
  uint8_t row[W];
  for (int y = 0; y < H / 2; y++) {
    uint8_t* a = gray + y * W;
    uint8_t* b = gray + (H - 1 - y) * W;
    memcpy(row, a, W); memcpy(a, b, W); memcpy(b, row, W);
  }

  g_server->sendHeader("Cache-Control", "no-store");
  g_server->setContentLength(SIZE);
  g_server->send(200, "image/bmp", "");
  g_server->client().write(bmp, SIZE);
  free(bmp);
}

}  // namespace

void webBegin(uint16_t port) {
  g_server = new WebServer(port);
  g_server->on("/", HTTP_GET, handleRoot);
  g_server->on("/api/status", HTTP_GET, handleStatus);
  g_server->on("/api/config", HTTP_POST, handleConfig);
  g_server->on("/api/reset", HTTP_POST, handleReset);
  g_server->on("/frame.jpg", HTTP_GET, handleFrame);
  g_server->on("/model_input.bmp", HTTP_GET, handleModelInput);
  g_server->onNotFound([]() { g_server->send(404, "text/plain", "no encontrado"); });
  g_server->begin();
  Serial.printf("[web] servidor en http://%s:%u/\n", WiFi.localIP().toString().c_str(), port);
}

void webLoop() {
  if (g_server) g_server->handleClient();
}
