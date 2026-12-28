#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/Theme.h"
#include "../display/Touch.h"
#include "Screens.h"

/*
 * Calibracion del tactil: 5 cruces (4 esquinas + centro) y ajuste afin por
 * minimos cuadrados (TouchCalib). Cada punto promedia hasta 16 lecturas
 * tomadas con el dedo apoyado, descartando las 2 primeras (el panel
 * resistivo aun se esta asentando). Despues, fase de PRUEBA: el punto
 * dibujado debe caer bajo el dedo; solo entonces se GUARDA en NVS. Si se
 * sale sin guardar, se restaura la calibracion anterior.
 *
 * Tambien se lanza por serie con 'k' (por si el tactil esta tan mal que no
 * se puede llegar al boton CALIBRAR).
 */

namespace {
constexpr ScreenPoint kTargets[CalibScreen::kPoints] = {
    {30, 30}, {SCREEN_W - 31, 30}, {SCREEN_W - 31, SCREEN_H - 31}, {30, SCREEN_H - 31},
    {SCREEN_W / 2, SCREEN_H / 2}};
constexpr uint8_t  kSkip = 2, kMaxSamples = 16, kMinSamples = 4;
constexpr uint32_t kSampleMs = 10, kBlockMs = 400;
constexpr float    kMaxResidualPx = 12.0f;

const Button kSave  = {20,  194, 130, 38, "GUARDAR"};
const Button kRetry = {170, 194, 130, 38, "REPETIR"};

void centered(int16_t y, const char* s, uint16_t color, uint8_t size) {
    int16_t w = (int16_t)strlen(s) * 6 * size;
    display::text((SCREEN_W - w) / 2, y, s, color, theme::BG, size);
}
}  // namespace

void CalibScreen::drawCross(uint8_t idx, uint16_t color) {
    Adafruit_ILI9341& t = display::tft();
    const int16_t x = kTargets[idx].x, y = kTargets[idx].y;
    t.drawFastHLine(x - 12, y, 25, color);
    t.drawFastVLine(x, y - 12, 25, color);
    t.drawCircle(x, y, 7, color);
}

void CalibScreen::enter() {
    previous_ = touch::calibration();
    saved_ = false;
    if (!touch::available()) {
        phase_ = Phase::NO_TOUCH;
        centered(100, "No hay tactil detectado", theme::ERROR, 2);
        blockUntil_ = millis() + 1500;
        return;
    }
    startPoints();
}

void CalibScreen::leave() {
    if (!saved_) touch::applyCalibration(previous_);
}

void CalibScreen::startPoints() {
    display::tft().fillScreen(theme::BG);
    phase_ = Phase::POINTS;
    idx_ = 0;
    sumX_ = sumY_ = 0;
    count_ = skip_ = 0;
    centered(64, "Pulsa el centro de cada cruz", theme::TEXT, 1);
    centered(76, "y mantenlo un momento", theme::MUTED, 1);
    centered(160, "Punto 1 / 5", theme::ACCENT, 2);
    drawCross(0, theme::ACCENT);
    blockUntil_ = millis() + kBlockMs;      /* ignora el toque que abrio esta pantalla */
}

void CalibScreen::samplePoint(uint32_t now) {
    static uint32_t lastSample = 0;
    if (now < blockUntil_ || now - lastSample < kSampleMs) return;
    lastSample = now;

    int16_t rx, ry;
    if (touch::readRaw(rx, ry)) {
        if (skip_ < kSkip) { skip_++; return; }
        if (count_ < kMaxSamples) { sumX_ += rx; sumY_ += ry; count_++; }
        if (count_ == 1) drawCross(idx_, theme::STILL);        /* "te estoy leyendo" */
        return;
    }
    if (count_ >= kMinSamples) {                               /* se levanto: punto valido */
        raw_[idx_] = RawPoint{(int16_t)(sumX_ / count_), (int16_t)(sumY_ / count_)};
        Serial.printf("[calib] punto %u (%d,%d) -> raw (%d,%d) con %u muestras\n", idx_ + 1,
                      kTargets[idx_].x, kTargets[idx_].y, raw_[idx_].x, raw_[idx_].y, count_);
        drawCross(idx_, theme::BG);
        idx_++;
        blockUntil_ = now + kBlockMs;
        if (idx_ == kPoints) {
            finishPoints();
        } else {
            char msg[16];
            snprintf(msg, sizeof msg, "Punto %u / %u", idx_ + 1, kPoints);
            centered(160, msg, theme::ACCENT, 2);
            drawCross(idx_, theme::ACCENT);
        }
    } else if (count_ > 0) {
        drawCross(idx_, theme::ACCENT);                        /* toque demasiado corto */
    }
    sumX_ = sumY_ = 0;
    count_ = skip_ = 0;
}

void CalibScreen::finishPoints() {
    Affine m;
    const bool solved = solveAffine(raw_, kTargets, kPoints, m);
    const float residual = solved ? maxResidualPx(m, raw_, kTargets, kPoints) : 999.0f;
    Serial.printf("[calib] a=%.5f b=%.5f c=%.2f d=%.5f e=%.5f f=%.2f  error max %.1f px\n",
                  m.a, m.b, m.c, m.d, m.e, m.f, residual);
    if (!solved || !plausibleAffine(m) || residual > kMaxResidualPx || !touch::applyCalibration(m)) {
        display::tft().fillScreen(theme::BG);
        char msg[32];
        snprintf(msg, sizeof msg, "Error %.0f px: repite", residual);
        centered(110, msg, theme::ERROR, 2);
        delay(1200);
        startPoints();
        return;
    }
    startTest(residual);
}

void CalibScreen::startTest(float residual) {
    phase_ = Phase::TEST;
    lastDotX_ = lastDotY_ = -1;
    display::tft().fillScreen(theme::BG);
    centered(20, "PRUEBA: toca en cualquier sitio", theme::TEXT, 1);
    centered(32, "el punto debe quedar bajo tu dedo", theme::MUTED, 1);
    char msg[32];
    snprintf(msg, sizeof msg, "error de ajuste %.1f px", residual);
    centered(48, msg, theme::ACCENT, 1);
    drawButton(kSave, true);
    drawButton(kRetry);
}

void CalibScreen::update(uint32_t now) {
    if (phase_ == Phase::POINTS) samplePoint(now);
    else if (phase_ == Phase::NO_TOUCH && now > blockUntil_) ui::go(ScreenId::CONFIG);
}

void CalibScreen::onPress(int16_t x, int16_t y) {
    if (phase_ != Phase::TEST || y >= kSave.y - 6) return;     /* no pintar sobre los botones */
    Adafruit_ILI9341& t = display::tft();
    if (lastDotX_ >= 0) t.fillCircle(lastDotX_, lastDotY_, 4, theme::BG);
    t.fillCircle(x, y, 4, theme::APPROACH);
    lastDotX_ = x;
    lastDotY_ = y;
}

void CalibScreen::onTap(int16_t x, int16_t y) {
    if (phase_ != Phase::TEST) return;
    if (kSave.contains(x, y)) {
        saved_ = touch::saveCalibration();
        Serial.printf("[calib] %s\n", saved_ ? "guardada en NVS" : "ERROR al guardar");
        ui::go(ScreenId::CONFIG);
    } else if (kRetry.contains(x, y)) {
        touch::applyCalibration(previous_);
        startPoints();
    }
}
