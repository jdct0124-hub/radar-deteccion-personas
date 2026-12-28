#include "StatusLed.h"

#include <Arduino.h>

#include "../config/Config.h"
#include "../radar/Motion.h"

namespace statusLed {

namespace {

constexpr uint32_t kPeriodMs = 50;

struct Rgb {
    uint8_t r, g, b;
    bool operator!=(const Rgb& o) const { return r != o.r || g != o.g || b != o.b; }
};

Rgb    s_last = {1, 1, 1};   /* distinto de "apagado" para forzar la 1a escritura */
bool   s_ready = false;

Rgb colorFor(const RadarSnapshot& s) {
    if (s.link != RadarLink::OK) return Rgb{0, 0, 0};
    const int8_t i = ledTargetIndex(s.tracks, ld2450::kMaxTargets);
    if (i < 0) return Rgb{0, 0, 0};
    const Track& t = s.tracks[i];
    const uint8_t k = t.held ? LED_RGB_LEVEL / 4 : LED_RGB_LEVEL;
    switch (motionOf(t.speed)) {
        case Motion::APPROACHING: return Rgb{k, 0, 0};
        case Motion::RECEDING:    return Rgb{0, k, 0};
        default:                  return Rgb{k, (uint8_t)(k * 6 / 10), 0};   /* ambar/amarillo */
    }
}

}  // namespace

void begin() {
    rgbLedWrite(LED_RGB_PIN, 0, 0, 0);
    s_last = Rgb{0, 0, 0};
    s_ready = true;
}

void update(uint32_t now) {
    static uint32_t lastMs = 0;
    if (!s_ready || now - lastMs < kPeriodMs) return;
    lastMs = now;
    RadarSnapshot s;
    radarModel::snapshot(s);
    const Rgb c = colorFor(s);
    if (c != s_last) {
        rgbLedWrite(LED_RGB_PIN, c.r, c.g, c.b);
        s_last = c;
    }
}

}  // namespace statusLed
