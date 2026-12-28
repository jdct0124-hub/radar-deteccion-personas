#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/Theme.h"
#include "../radar/Motion.h"
#include "../radar/RadarModel.h"
#include "../storage/Settings.h"
#include "../system/SystemState.h"
#include "Screens.h"

/*
 * RADAR (barra + abanico 320x154 + tabla de 3 filas) y PANTALLA COMPLETA
 * (abanico 320x240, nada mas). En completa solo aparece texto si se pierde
 * la senal del radar: un radar congelado sin aviso pareceria "sin objetivos".
 *
 * Cadencia: se redibuja cuando el modelo cambia (~20 Hz, lo que manda el
 * LD2450), con un tope de ~30 FPS. Redibujar mas rapido que los datos no
 * aporta nada y robaria SPI al tactil.
 */

namespace {
constexpr Viewport kNormalVp = {0, kStatusBarH, SCREEN_W, 154};
constexpr Viewport kFullVp   = {0, 0, SCREEN_W, SCREEN_H};
constexpr int16_t  kTableY   = kStatusBarH + 154 + 4;
constexpr int16_t  kRowH     = 20;
constexpr uint32_t kTableMs  = 200;

const char* motionName(const Track& t) {
    if (t.held) return "RETENIDO";
    switch (motionOf(t.speed)) {
        case Motion::APPROACHING: return "ACERCA";
        case Motion::RECEDING:    return "ALEJA";
        default:                  return "QUIETO";
    }
}
}  // namespace

void RadarScreen::enter() {
    renderer_.configure(fullscreen_ ? kFullVp : kNormalVp, fullscreen_);
    needFull_ = true;
    lastSeq_ = 0;
    lastFrameMs_ = 0;
    lastTableMs_ = 0;
    memset(rows_, 0, sizeof rows_);
    fpsWindowMs_ = millis();
    frames_ = sumUs_ = maxUs_ = 0;
    if (!frameCanvas().ready()) {
        const int16_t y = fullscreen_ ? 110 : 90;
        display::text(20, y, "SIN MEMORIA PARA EL RADAR", theme::ERROR, theme::BG, 2);
    }
}

void RadarScreen::drawTable(const RadarSnapshot& s, bool force) {
    char row[54];
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        const Track& t = s.tracks[i];
        uint16_t col = theme::BG;
        if (t.visible) {
            float d = sqrtf((float)t.x * t.x + (float)t.y * t.y) / 1000.0f;
            snprintf(row, sizeof row, "T%u X%+5.2f Y%5.2f d%5.2fm %+4dcm/s %s",
                     (unsigned)(i + 1), t.x / 1000.0f, t.y / 1000.0f, d, (int)t.speed,
                     motionName(t));
            col = trackColor(t);
        } else if (i == 0 && s.visible == 0) {
            snprintf(row, sizeof row, "Sin objetivos. Toca el radar: pantalla completa");
        } else {
            row[0] = '\0';
        }
        if (!force && strcmp(row, rows_[i]) == 0) continue;
        strncpy(rows_[i], row, sizeof rows_[i] - 1);
        const int16_t y = kTableY + i * kRowH;
        display::tft().fillRect(4, y, 8, 8, col);
        display::text(16, y, row, t.visible ? theme::TEXT : theme::MUTED, theme::BG, 1, SCREEN_W - 18);
    }
}

void RadarScreen::update(uint32_t now) {
    const uint32_t seq = radarModel::seq();
    const uint32_t rev = settings::revision();
    const bool changed = seq != lastSeq_ || rev != lastRev_ || needFull_;
    if (!changed || now - lastFrameMs_ < UI_MIN_FRAME_MS) return;

    RadarSnapshot s;
    radarModel::snapshot(s);
    const SettingsData st = settings::get();

    const uint32_t t0 = micros();
    const bool ok = renderer_.render(s, st, needFull_ || rev != lastRev_);
    const uint32_t dt = micros() - t0;

    if (!fullscreen_ && (needFull_ || now - lastTableMs_ >= kTableMs)) {
        drawTable(s, needFull_);
        lastTableMs_ = now;
    }
    needFull_ = false;
    lastSeq_ = seq;
    lastRev_ = rev;
    lastFrameMs_ = now;
    if (!ok) return;

    sys().renderLastUs.store(dt);
    frames_++;
    sumUs_ += dt;
    if (dt > maxUs_) maxUs_ = dt;
    if (now - fpsWindowMs_ >= 1000) {
        SystemState& sy = sys();
        sy.uiFpsX10.store((uint16_t)(frames_ * 10000UL / (now - fpsWindowMs_)));
        sy.renderAvgUs.store(frames_ ? sumUs_ / frames_ : 0);
        sy.renderMaxUs.store(maxUs_);
        fpsWindowMs_ = now;
        frames_ = sumUs_ = maxUs_ = 0;
    }
}

void RadarScreen::onTap(int16_t x, int16_t y) {
    (void)x;
    if (fullscreen_) { ui::go(ScreenId::RADAR); return; }
    if (y >= kNormalVp.y && y < kNormalVp.y + kNormalVp.h) ui::go(ScreenId::FULLSCREEN);
}
