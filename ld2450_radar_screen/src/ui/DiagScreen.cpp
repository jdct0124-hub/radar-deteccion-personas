#include <Arduino.h>
#include <esp_heap_caps.h>
#include <stdio.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/FrameCanvas.h"
#include "../display/Theme.h"
#include "../display/Touch.h"
#include "../radar/RadarModel.h"
#include "../system/SystemState.h"
#include "Screens.h"

/*
 * DIAGNOSTICO: metricas MEDIDAS en el propio equipo (no estimaciones), a 1 Hz.
 * Columna izquierda = radar/UART, derecha = sistema. Es donde comprobar que
 * no se pierden tramas, cuanto tarda un fotograma y cuanta pila sobra.
 */

namespace {
constexpr int16_t  kTop = kStatusBarH + 6;
constexpr int16_t  kLineH = 12;
constexpr int16_t  kColX[2] = {4, 164};
constexpr int16_t  kKeyW = 66, kValW = 88;
constexpr uint32_t kPeriodMs = 1000;

uint32_t stackFree(TaskHandle_t h) {
    return h ? (uint32_t)uxTaskGetStackHighWaterMark(h) : 0;   /* en ESP-IDF: bytes */
}

void kb(char* out, size_t cap, size_t bytes) {
    snprintf(out, cap, "%u KB", (unsigned)(bytes / 1024));
}
}  // namespace

void DiagScreen::line(uint8_t col, uint8_t row, const char* key, const char* val, uint16_t color) {
    const int16_t y = kTop + row * kLineH;
    display::text(kColX[col], y, key, theme::MUTED, theme::BG, 1, kKeyW);
    display::text(kColX[col] + kKeyW, y, val, color, theme::BG, 1, kValW);
}

void DiagScreen::enter() {
    lastMs_ = 0;
    update(millis());
}

void DiagScreen::update(uint32_t now) {
    if (lastMs_ && now - lastMs_ < kPeriodMs) return;
    lastMs_ = now;

    RadarSnapshot s;
    radarModel::snapshot(s);
    SystemState& st = sys();
    char v[24];
    uint8_t r = 0;

    /* ── radar ── */
    const uint16_t linkCol = s.link == RadarLink::OK ? theme::ACCENT : theme::ERROR;
    line(0, r++, "RADAR", radarModel::linkName(s.link), linkCol);
    snprintf(v, sizeof v, "%u.%u Hz", s.stats.fpsX10 / 10, s.stats.fpsX10 % 10);
    line(0, r++, "tramas/s", v, theme::TEXT);
    snprintf(v, sizeof v, "%lu", (unsigned long)s.stats.dataFrames);
    line(0, r++, "tramas OK", v, theme::TEXT);
    snprintf(v, sizeof v, "%lu", (unsigned long)s.stats.badFrames);
    line(0, r++, "tramas mal", v, s.stats.badFrames ? theme::WARN : theme::TEXT);
    snprintf(v, sizeof v, "%lu", (unsigned long)s.stats.discardedBytes);
    line(0, r++, "bytes desc", v, theme::TEXT);
    snprintf(v, sizeof v, "%lu", (unsigned long)s.stats.uartErrors);
    line(0, r++, "err UART", v, s.stats.uartErrors ? theme::ERROR : theme::TEXT);
    snprintf(v, sizeof v, "%lu", (unsigned long)s.stats.uartReopens);
    line(0, r++, "reaperturas", v, theme::TEXT);
    if (s.link == RadarLink::WAITING) snprintf(v, sizeof v, "nunca");
    else snprintf(v, sizeof v, "%lu ms", (unsigned long)(now - s.stats.lastFrameMs));
    line(0, r++, "ult. trama", v, theme::TEXT);
    line(0, r++, "firmware", s.info.firmware[0] ? s.info.firmware : "?", theme::TEXT);
    line(0, r++, "modo", s.info.trackingMode == 2 ? "multi" : s.info.trackingMode == 1 ? "uno" : "?",
         theme::TEXT);
    snprintf(v, sizeof v, "%u / %u", (unsigned)s.present, (unsigned)s.visible);
    line(0, r++, "pres/visib", v, theme::TEXT);
    snprintf(v, sizeof v, "GPIO%d/%d", PIN_RADAR_RX, PIN_RADAR_TX);
    line(0, r++, "RX/TX", v, theme::MUTED);

    /* ── sistema ── */
    r = 0;
    formatUptime(now / 1000, v, sizeof v);
    line(1, r++, "uptime", v, theme::TEXT);
    snprintf(v, sizeof v, "%lu MHz", (unsigned long)getCpuFrequencyMhz());
    line(1, r++, "CPU", v, theme::TEXT);
    kb(v, sizeof v, heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    line(1, r++, "heap int", v, theme::TEXT);
    kb(v, sizeof v, heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL));
    line(1, r++, "heap min", v, theme::TEXT);
    kb(v, sizeof v, heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    line(1, r++, "bloque max", v, theme::TEXT);
    kb(v, sizeof v, heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    line(1, r++, "PSRAM libre", v, theme::TEXT);
    snprintf(v, sizeof v, "%lu/%lu/%lu", (unsigned long)stackFree(st.radarTask),
             (unsigned long)stackFree(st.netTask), (unsigned long)stackFree(st.uiTask));
    line(1, r++, "pila r/n/ui", v, theme::TEXT);
    uint16_t fps = st.uiFpsX10.load();
    snprintf(v, sizeof v, "%u.%u", fps / 10, fps % 10);
    line(1, r++, "FPS radar", v, theme::TEXT);
    snprintf(v, sizeof v, "%.1f/%.1f ms", st.renderAvgUs.load() / 1000.0f, st.renderMaxUs.load() / 1000.0f);
    line(1, r++, "render a/m", v, theme::TEXT);
    line(1, r++, "tactil", touch::available() ? "XPT2046" : "no", theme::TEXT);
    snprintf(v, sizeof v, "%s 0x%02X", compStateName(st.display), st.displayMode);
    line(1, r++, "display", v, st.display == CompState::OK ? theme::TEXT : theme::WARN);
    line(1, r++, "framebuf", frameCanvas().ready() ? (frameCanvas().hasBackground() ? "PSRAM x2" : "RAM int")
                                                   : "NO", theme::TEXT);
    line(1, r++, "reset", resetReasonName(), theme::TEXT);

    /* ── red ── */
    WifiState w = st.wifi.load();
    char net[56];
    if (w == WifiState::AP_READY)
        snprintf(net, sizeof net, "WiFi AP %s  %s  clientes %u  http %lu", AP_SSID, AP_IP_STR,
                 (unsigned)st.apClients.load(), (unsigned long)st.httpRequests.load());
    else
        snprintf(net, sizeof net, "WiFi %s", wifiStateName(w));
    display::text(4, SCREEN_H - 12, net, theme::LABEL, theme::BG, 1, SCREEN_W - 8);
}
