#include "NetTask.h"

#include <Arduino.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>

#include "../config/Config.h"
#include "../radar/RadarModel.h"
#include "../radar/RadarTask.h"
#include "../storage/Settings.h"
#include "../system/SystemState.h"
#include "WebPage.h"

namespace netTask {

namespace {

constexpr uint32_t kRetryMs   = 10000;
constexpr uint32_t kClientsMs = 1000;

WebServer s_server(HTTP_PORT);
bool      s_serverStarted = false;

/* Escritor JSON sobre buffer fijo: sin String, sin heap, y si no cabe
 * se marca como desbordado en vez de escribir fuera. */
class JsonBuf {
public:
    JsonBuf(char* b, size_t cap) : b_(b), cap_(cap) { b_[0] = '\0'; }
    void add(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
        if (overflow_) return;
        va_list ap;
        va_start(ap, fmt);
        int w = vsnprintf(b_ + n_, cap_ - n_, fmt, ap);
        va_end(ap);
        if (w < 0 || (size_t)w >= cap_ - n_) { overflow_ = true; b_[n_] = '\0'; return; }
        n_ += (size_t)w;
    }
    bool        ok() const { return !overflow_; }
    const char* str() const { return b_; }

private:
    char*  b_;
    size_t cap_;
    size_t n_ = 0;
    bool   overflow_ = false;
};

void sendJson(const JsonBuf& j) {
    s_server.sendHeader("Cache-Control", "no-store");
    if (j.ok()) s_server.send(200, "application/json", j.str());
    else        s_server.send(500, "application/json", "{\"error\":\"json\"}");
}

void countRequest() { sys().httpRequests++; }

/* Entero estricto: todo el argumento debe ser numerico y caber en [lo,hi]. */
bool argInt(const char* name, long lo, long hi, long& out) {
    if (!s_server.hasArg(name)) return false;
    String v = s_server.arg(name);
    if (v.length() == 0 || v.length() > 6) return false;
    char* end = nullptr;
    long x = strtol(v.c_str(), &end, 10);
    if (end == v.c_str() || *end != '\0' || x < lo || x > hi) return false;
    out = x;
    return true;
}

/* ── handlers ─────────────────────────────────────────────────────────── */

void handleRoot() {
    countRequest();
    s_server.send_P(200, "text/html", INDEX_HTML);
}

void handleData() {
    countRequest();
    RadarSnapshot s;
    radarModel::snapshot(s);
    const SettingsData st = settings::get();
    char buf[512];
    JsonBuf j(buf, sizeof buf);
    j.add("{\"max_range\":%u,\"fov\":%d,\"radar\":\"%s\",\"targets\":[",
          st.rangeMm, 60, radarModel::linkName(s.link));
    bool first = true;
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        const Track& t = s.tracks[i];
        if (!t.visible || t.held) continue;     /* como la web original: solo los detectados */
        float dist = sqrtf((float)t.rawX * t.rawX + (float)t.rawY * t.rawY) / 10.0f;
        float ang  = atan2f((float)t.rawX, (float)t.rawY) * 180.0f / (float)M_PI;
        j.add("%s{\"id\":%u,\"x\":%d,\"y\":%d,\"v\":%d,\"dist\":%.1f,\"ang\":%.1f}",
              first ? "" : ",", (unsigned)(i + 1), t.rawX, t.rawY, t.speed, dist, ang);
        first = false;
    }
    j.add("]}");
    sendJson(j);
}

void writeConfig(JsonBuf& j) {
    const SettingsData s = settings::get();
    j.add("{\"range_mm\":%u,\"smoothing\":%u,\"hold_ms\":%u,\"trails\":%s,\"labels\":%s,"
          "\"mirror_x\":%s,\"wifi\":%s,\"dirty\":%s}",
          s.rangeMm, s.smoothing, s.holdMs, s.trails ? "true" : "false",
          s.labels ? "true" : "false", s.mirrorX ? "true" : "false",
          s.wifiEnabled ? "true" : "false", settings::dirty() ? "true" : "false");
}

void handleConfigGet() {
    countRequest();
    char buf[256];
    JsonBuf j(buf, sizeof buf);
    writeConfig(j);
    sendJson(j);
}

/* "wifi" no se acepta por la web a proposito: apagarlo desde el navegador
 * cortaria la propia conexion; se hace desde la TFT. */
void handleConfigPost() {
    countRequest();
    SettingsData s = settings::get();
    long v;
    bool bad = false;
    auto num = [&](const char* k, long lo, long hi, auto apply) {
        if (!s_server.hasArg(k)) return;
        if (argInt(k, lo, hi, v)) apply(v); else bad = true;
    };
    num("range_mm", 0, 60000, [&](long x) { s.rangeMm = (uint16_t)x; });
    num("smoothing", 0, 255, [&](long x) { s.smoothing = (uint8_t)x; });
    num("hold_ms", 0, 60000, [&](long x) { s.holdMs = (uint16_t)x; });
    num("trails", 0, 1, [&](long x) { s.trails = x != 0; });
    num("labels", 0, 1, [&](long x) { s.labels = x != 0; });
    num("mirror_x", 0, 1, [&](long x) { s.mirrorX = x != 0; });
    if (bad) { s_server.send(400, "application/json", "{\"error\":\"parametro invalido\"}"); return; }
    settings::set(s);                         /* sanea a los rangos validos */
    long save = 0;
    if (argInt("save", 0, 1, save) && save == 1 && !settings::save()) {
        s_server.send(500, "application/json", "{\"error\":\"nvs\"}");
        return;
    }
    handleConfigGet();
}

void handleStatus() {
    countRequest();
    RadarSnapshot s;
    radarModel::snapshot(s);
    SystemState& st = sys();
    char buf[512];
    JsonBuf j(buf, sizeof buf);
    j.add("{\"fw\":\"%s\",\"uptime_s\":%lu,\"heap\":%u,\"heap_min\":%u,\"psram\":%u,",
          FW_VERSION, (unsigned long)(millis() / 1000),
          (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
          (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
          (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    j.add("\"radar\":{\"link\":\"%s\",\"fps\":%.1f,\"frames\":%lu,\"bad\":%lu,\"uart_errors\":%lu,"
          "\"firmware\":\"%s\",\"mode\":%d,\"present\":%u},",
          radarModel::linkName(s.link), s.stats.fpsX10 / 10.0f, (unsigned long)s.stats.dataFrames,
          (unsigned long)s.stats.badFrames, (unsigned long)s.stats.uartErrors,
          s.info.firmware, s.info.trackingMode, (unsigned)s.present);
    j.add("\"ui\":{\"fps\":%.1f,\"render_avg_ms\":%.2f,\"render_max_ms\":%.2f},"
          "\"clients\":%u,\"http\":%lu}",
          st.uiFpsX10.load() / 10.0f, st.renderAvgUs.load() / 1000.0f,
          st.renderMaxUs.load() / 1000.0f, (unsigned)st.apClients.load(),
          (unsigned long)st.httpRequests.load());
    sendJson(j);
}

void handleRadarCmd() {
    countRequest();
    static const struct { const char* name; RadarCommand cmd; } kCmds[] = {
        {"query", RadarCommand::QUERY_INFO},  {"single", RadarCommand::SET_SINGLE},
        {"multi", RadarCommand::SET_MULTI},   {"restart", RadarCommand::RESTART},
        {"bt_on", RadarCommand::BLUETOOTH_ON}, {"bt_off", RadarCommand::BLUETOOTH_OFF},
    };
    String c = s_server.arg("cmd");
    for (const auto& k : kCmds) {
        if (c == k.name) {
            bool queued = radarTask::post(k.cmd);
            s_server.send(queued ? 202 : 503, "application/json",
                          queued ? "{\"queued\":true}" : "{\"error\":\"cola llena\"}");
            return;
        }
    }
    s_server.send(400, "application/json", "{\"error\":\"cmd desconocido\"}");
}

void registerRoutes() {
    s_server.on("/", HTTP_GET, handleRoot);
    s_server.on("/data", HTTP_GET, handleData);
    s_server.on("/api/status", HTTP_GET, handleStatus);
    s_server.on("/api/config", HTTP_GET, handleConfigGet);
    s_server.on("/api/config", HTTP_POST, handleConfigPost);
    s_server.on("/api/radar", HTTP_POST, handleRadarCmd);
    s_server.onNotFound([] { countRequest(); s_server.send(404, "text/plain", "404"); });
}

/* ── WiFi ─────────────────────────────────────────────────────────────── */

bool startAp() {
    sys().wifi.store(WifiState::STARTING);
    WiFi.mode(WIFI_AP);
    bool ok = WiFi.softAP(AP_SSID, AP_PASS);
    if (ok) {
        if (!s_serverStarted) { registerRoutes(); s_serverStarted = true; }
        s_server.begin();
    }
    sys().wifi.store(ok ? WifiState::AP_READY : WifiState::FAIL);
    return ok;
}

void stopAp() {
    if (s_serverStarted) s_server.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    sys().apClients.store(0);
    sys().wifi.store(WifiState::OFF);
}

void taskBody(void*) {
    uint32_t lastTry = 0, lastClients = 0;
    for (;;) {
        const bool want = settings::get().wifiEnabled;
        const WifiState w = sys().wifi.load();
        const uint32_t now = millis();
        if (want && w != WifiState::AP_READY && (lastTry == 0 || now - lastTry >= kRetryMs)) {
            lastTry = now;
            startAp();
        } else if (!want && w != WifiState::OFF) {
            stopAp();
            lastTry = 0;
        }
        if (sys().wifi.load() == WifiState::AP_READY) {
            s_server.handleClient();
            if (now - lastClients >= kClientsMs) {
                lastClients = now;
                sys().apClients.store((uint8_t)WiFi.softAPgetStationNum());
            }
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

}  // namespace

bool begin() {
    return xTaskCreatePinnedToCore(taskBody, "net", NET_TASK_STACK, nullptr, NET_TASK_PRIO,
                                   &sys().netTask, NET_TASK_CORE) == pdPASS;
}

}  // namespace netTask
