#include "RadarTracker.h"

#include <math.h>

namespace {

void resetTrack(Track& t) {
    t = Track{};
}

void pushTrail(Track& t, int16_t x, int16_t y) {
    if (t.trailCount > 0) {
        uint8_t last = (uint8_t)((t.trailHead + kTrailLen - 1) % kTrailLen);
        int32_t dx = x - t.trailX[last], dy = y - t.trailY[last];
        if (dx * dx + dy * dy < kTrailMinStepMm * kTrailMinStepMm) return;
    }
    t.trailX[t.trailHead] = x;
    t.trailY[t.trailHead] = y;
    t.trailHead = (uint8_t)((t.trailHead + 1) % kTrailLen);
    if (t.trailCount < kTrailLen) t.trailCount++;
}

int16_t roundMm(float v) {
    return (int16_t)lroundf(v);
}

}  // namespace

float smoothingAlpha(uint8_t level) {
    switch (level) {
        case 1:  return 0.60f;
        case 2:  return 0.40f;
        case 3:  return 0.25f;
        default: return 1.00f;   /* 0 = sin filtro */
    }
}

void trailPoint(const Track& t, uint8_t k, int16_t& x, int16_t& y) {
    uint8_t start = (uint8_t)((t.trailHead + kTrailLen - t.trailCount) % kTrailLen);
    uint8_t idx   = (uint8_t)((start + k) % kTrailLen);
    x = t.trailX[idx];
    y = t.trailY[idx];
}

bool RadarTracker::update(const ld2450::DataFrame& f, uint32_t nowMs,
                          const TrackerConfig& cfg) {
    bool changed = false;
    const float alpha = smoothingAlpha(cfg.smoothing);
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        const ld2450::RawTarget& r = f.targets[i];
        Track& t = tracks_[i];
        if (r.active) {
            int16_t rx = cfg.mirrorX ? (int16_t)-r.x : r.x;
            float dx = rx - t.fx, dy = r.y - t.fy;
            bool restart = !t.visible ||
                           dx * dx + dy * dy > (float)(kJumpResetMm * kJumpResetMm);
            if (restart) {
                resetTrack(t);
                t.fx = rx;
                t.fy = r.y;
            } else {
                t.fx += alpha * dx;
                t.fy += alpha * dy;
            }
            t.visible    = true;
            t.held       = false;
            t.rawX       = rx;
            t.rawY       = r.y;
            t.x          = roundMm(t.fx);
            t.y          = roundMm(t.fy);
            t.speed      = r.speed;
            t.resolution = r.resolution;
            t.lastSeenMs = nowMs;
            pushTrail(t, t.x, t.y);
            changed = true;
        } else if (t.visible && !t.held) {
            if (cfg.holdMs == 0) resetTrack(t);
            else t.held = true;
            changed = true;
        }
    }
    return expire(nowMs, cfg) || changed;
}

bool RadarTracker::expire(uint32_t nowMs, const TrackerConfig& cfg) {
    bool changed = false;
    for (Track& t : tracks_) {
        if (t.visible && t.held && (uint32_t)(nowMs - t.lastSeenMs) > cfg.holdMs) {
            resetTrack(t);
            changed = true;
        }
    }
    return changed;
}

void RadarTracker::clear() {
    for (Track& t : tracks_) resetTrack(t);
}

uint8_t RadarTracker::presentCount() const {
    uint8_t n = 0;
    for (const Track& t : tracks_) n += (t.visible && !t.held) ? 1 : 0;
    return n;
}

uint8_t RadarTracker::visibleCount() const {
    uint8_t n = 0;
    for (const Track& t : tracks_) n += t.visible ? 1 : 0;
    return n;
}
