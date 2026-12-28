#include "Motion.h"

Motion motionOf(int16_t speedCmS) {
    if (speedCmS < -kStillSpeedCmS) return Motion::APPROACHING;
    if (speedCmS > kStillSpeedCmS) return Motion::RECEDING;
    return Motion::STILL;
}

int8_t ledTargetIndex(const Track* tracks, uint8_t n) {
    int8_t best = -1;
    bool bestHeld = true;
    int32_t bestD2 = 0;
    for (uint8_t i = 0; i < n; i++) {
        const Track& t = tracks[i];
        if (!t.visible) continue;
        const int32_t d2 = (int32_t)t.x * t.x + (int32_t)t.y * t.y;
        /* un presente siempre gana a un retenido; a igualdad, el mas cercano */
        const bool better = best < 0 || (bestHeld && !t.held) ||
                            (bestHeld == t.held && d2 < bestD2);
        if (better) { best = (int8_t)i; bestHeld = t.held; bestD2 = d2; }
    }
    return best;
}
