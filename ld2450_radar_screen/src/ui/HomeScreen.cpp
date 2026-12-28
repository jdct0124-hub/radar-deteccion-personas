#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/Theme.h"
#include "../radar/RadarModel.h"
#include "../system/SystemState.h"
#include "Screens.h"

/*
 * HOME: resumen en 4 lineas + 4 accesos grandes (dedo, no estilete).
 *
 *   Radar      OK  9.9 Hz
 *   Objetivos  2
 *   WiFi       AP  1 cliente
 *   192.168.4.1   heap 212K   0:12:34
 *   [ RADAR      ] [ PANTALLA   ]
 *                  [ COMPLETA   ]
 *   [ AJUSTES    ] [ DIAGNOSTICO]
 */

namespace {
const Button kRadar  = {4,   112, 154, 60, "RADAR"};
const Button kFull   = {162, 112, 154, 60, "PANTALLA\nCOMPLETA"};
const Button kConfig = {4,   176, 154, 60, "AJUSTES"};
const Button kDiag   = {162, 176, 154, 60, "DIAGNOSTICO"};

constexpr int16_t kRowY[4] = {30, 52, 74, 98};
constexpr int16_t kValX    = 136;
}  // namespace

void HomeScreen::enter() {
    memset(cache_, 0, sizeof cache_);
    display::text(6, kRowY[0], "Radar", theme::MUTED, theme::BG, 2);
    display::text(6, kRowY[1], "Objetivos", theme::MUTED, theme::BG, 2);
    display::text(6, kRowY[2], "WiFi", theme::MUTED, theme::BG, 2);
    drawButton(kRadar);
    drawButton(kFull);
    drawButton(kConfig);
    drawButton(kDiag);
    drawInfo(true);
    lastMs_ = millis();
}

void HomeScreen::drawInfo(bool force) {
    RadarSnapshot s;
    radarModel::snapshot(s);
    SystemState& st = sys();
    char v[4][48];

    if (s.link == RadarLink::OK)
        snprintf(v[0], sizeof v[0], "OK  %u.%u Hz", s.stats.fpsX10 / 10, s.stats.fpsX10 % 10);
    else
        snprintf(v[0], sizeof v[0], "%s", radarModel::linkName(s.link));
    snprintf(v[1], sizeof v[1], "%u", (unsigned)s.present);
    WifiState w = st.wifi.load();
    if (w == WifiState::AP_READY)
        snprintf(v[2], sizeof v[2], "AP %u cli", (unsigned)st.apClients.load());
    else
        snprintf(v[2], sizeof v[2], "%s", wifiStateName(w));
    char up[16];
    formatUptime(millis() / 1000, up, sizeof up);
    snprintf(v[3], sizeof v[3], "%s  heap %uK  %s",
             w == WifiState::AP_READY ? AP_IP_STR : "sin red",
             (unsigned)(ESP.getFreeHeap() / 1024), up);

    const uint16_t linkCol = s.link == RadarLink::OK ? theme::ACCENT
                           : s.link == RadarLink::WAITING ? theme::WARN : theme::ERROR;
    const uint16_t wifiCol = w == WifiState::AP_READY ? theme::ACCENT
                           : w == WifiState::FAIL ? theme::ERROR : theme::MUTED;
    const uint16_t colors[4] = {linkCol, theme::TEXT, wifiCol, theme::MUTED};
    for (int i = 0; i < 4; i++) {
        if (!force && strcmp(v[i], cache_[i]) == 0) continue;
        strncpy(cache_[i], v[i], sizeof cache_[i] - 1);
        if (i < 3) display::text(kValX, kRowY[i], v[i], colors[i], theme::BG, 2, SCREEN_W - kValX - 2);
        else       display::text(6, kRowY[i], v[i], colors[i], theme::BG, 1, SCREEN_W - 12);
    }
}

void HomeScreen::update(uint32_t nowMs) {
    if (nowMs - lastMs_ < UI_STATUS_PERIOD_MS) return;
    lastMs_ = nowMs;
    drawInfo(false);
}

void HomeScreen::onTap(int16_t x, int16_t y) {
    if (kRadar.contains(x, y))       ui::go(ScreenId::RADAR);
    else if (kFull.contains(x, y))   ui::go(ScreenId::FULLSCREEN);
    else if (kConfig.contains(x, y)) ui::go(ScreenId::CONFIG);
    else if (kDiag.contains(x, y))   ui::go(ScreenId::DIAG);
}
