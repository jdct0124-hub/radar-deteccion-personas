#include "RadarModel.h"

#include <Arduino.h>
#include <string.h>

#include "../config/Config.h"

namespace radarModel {

namespace {
portMUX_TYPE  s_lock = portMUX_INITIALIZER_UNLOCKED;
RadarTracker  s_tracker;            /* solo lo toca RadarTask */
RadarSnapshot s_state = {};
bool          s_gotFrame = false;   /* protegido por s_lock */

/* Copia el tracker al estado publicado. Llamar con el lock tomado. */
void publishTracksLocked() {
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) s_state.tracks[i] = s_tracker.track(i);
    s_state.present = s_tracker.presentCount();
    s_state.visible = s_tracker.visibleCount();
    s_state.seq++;
}

RadarLink linkFor(uint32_t nowMs, bool gotFrame, uint32_t lastMs) {
    if (!gotFrame) return RadarLink::WAITING;
    return (uint32_t)(nowMs - lastMs) <= RADAR_STALE_MS ? RadarLink::OK : RadarLink::STALE;
}
}  // namespace

void begin() {
    portENTER_CRITICAL(&s_lock);
    s_state = RadarSnapshot{};
    s_state.info.trackingMode = -1;
    s_gotFrame = false;
    portEXIT_CRITICAL(&s_lock);
}

/* El tracker se actualiza FUERA del lock (es estado privado de RadarTask);
 * dentro solo se copia el resultado. */
void ingest(const ld2450::DataFrame& f, uint32_t nowMs, const TrackerConfig& cfg) {
    s_tracker.update(f, nowMs, cfg);
    portENTER_CRITICAL(&s_lock);
    s_state.stats.lastFrameMs = nowMs;
    s_state.link = RadarLink::OK;
    s_gotFrame = true;
    publishTracksLocked();
    portEXIT_CRITICAL(&s_lock);
}

void tick(uint32_t nowMs, const TrackerConfig& cfg) {
    bool expired = s_tracker.expire(nowMs, cfg);
    portENTER_CRITICAL(&s_lock);
    RadarLink l = linkFor(nowMs, s_gotFrame, s_state.stats.lastFrameMs);
    bool linkChanged = l != s_state.link;
    s_state.link = l;
    if (expired) publishTracksLocked();
    else if (linkChanged) s_state.seq++;
    portEXIT_CRITICAL(&s_lock);
}

void clearTracks() {
    s_tracker.clear();
    portENTER_CRITICAL(&s_lock);
    publishTracksLocked();
    portEXIT_CRITICAL(&s_lock);
}

void setStats(const RadarStats& st) {
    portENTER_CRITICAL(&s_lock);
    uint32_t last = s_state.stats.lastFrameMs;
    s_state.stats = st;
    s_state.stats.lastFrameMs = last;   /* lo gestiona ingest() */
    portEXIT_CRITICAL(&s_lock);
}

void setFirmware(const char* fw) {
    portENTER_CRITICAL(&s_lock);
    strncpy(s_state.info.firmware, fw ? fw : "", sizeof s_state.info.firmware - 1);
    s_state.info.firmware[sizeof s_state.info.firmware - 1] = '\0';
    s_state.seq++;
    portEXIT_CRITICAL(&s_lock);
}

void setTrackingMode(int8_t mode) {
    portENTER_CRITICAL(&s_lock);
    s_state.info.trackingMode = mode;
    s_state.seq++;
    portEXIT_CRITICAL(&s_lock);
}

void setCmdState(RadarCmdState st) {
    portENTER_CRITICAL(&s_lock);
    s_state.info.cmdState = st;
    s_state.seq++;
    portEXIT_CRITICAL(&s_lock);
}

void setSimulated(bool on) {
    portENTER_CRITICAL(&s_lock);
    s_state.info.simulated = on;
    s_state.seq++;
    portEXIT_CRITICAL(&s_lock);
}

void snapshot(RadarSnapshot& out) {
    portENTER_CRITICAL(&s_lock);
    out = s_state;
    portEXIT_CRITICAL(&s_lock);
}

uint32_t seq() {
    portENTER_CRITICAL(&s_lock);
    uint32_t v = s_state.seq;
    portEXIT_CRITICAL(&s_lock);
    return v;
}

const char* linkName(RadarLink l) {
    switch (l) {
        case RadarLink::OK:    return "OK";
        case RadarLink::STALE: return "SIN DATOS";
        default:               return "ESPERANDO";
    }
}

}  // namespace radarModel
