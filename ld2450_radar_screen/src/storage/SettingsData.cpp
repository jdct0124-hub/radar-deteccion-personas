#include "SettingsData.h"

namespace {

uint16_t snap(uint32_t v, uint16_t lo, uint16_t hi, uint16_t step) {
    if (v < lo) v = lo;
    if (v > hi) v = hi;
    uint32_t k = (v - lo + step / 2) / step;
    uint32_t r = lo + k * step;
    return (uint16_t)(r > hi ? hi : r);
}

}  // namespace

SettingsData defaultSettings() {
    SettingsData s;
    s.rangeMm     = 6000;   /* el mismo MAX_RANGE_MM que tenia la web */
    s.smoothing   = 1;
    s.holdMs      = 300;
    s.trails      = true;
    s.labels      = true;
    s.mirrorX     = false;
    s.wifiEnabled = true;
    return s;
}

SettingsData sanitize(const SettingsData& in) {
    SettingsData s = in;
    s.rangeMm   = snap(in.rangeMm, kRangeMinMm, kRangeMaxMm, kRangeStepMm);
    s.smoothing = in.smoothing > kSmoothingMax ? kSmoothingMax : in.smoothing;
    s.holdMs    = snap(in.holdMs, 0, kHoldMaxMs, kHoldStepMs);
    return s;
}

bool isValid(const SettingsData& s) {
    return sameSettings(s, sanitize(s));
}

bool sameSettings(const SettingsData& a, const SettingsData& b) {
    return a.rangeMm == b.rangeMm && a.smoothing == b.smoothing &&
           a.holdMs == b.holdMs && a.trails == b.trails && a.labels == b.labels &&
           a.mirrorX == b.mirrorX && a.wifiEnabled == b.wifiEnabled;
}

const char* smoothingName(uint8_t level) {
    static const char* const kNames[] = {"OFF", "BAJO", "MEDIO", "ALTO"};
    return level <= kSmoothingMax ? kNames[level] : "?";
}
