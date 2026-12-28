/*
 * RadarTracker.h — Modelo de objetivos para presentacion (puro, sin Arduino).
 *
 * El LD2450 ya hace el tracking: cada uno de sus 3 huecos sigue a la misma
 * persona mientras la ve. Aqui NO se reasignan identidades; solo se anade lo
 * que la pantalla necesita para no "temblar" ni parpadear:
 *
 *   - EMA de posicion (configurable, 0 = sin filtro). A los ~20 Hz que da
 *     el LD2450, alfa 0.6 retrasa ~35 ms y alfa 0.25 ~150 ms.
 *   - Reinicio del filtro si el hueco salta mas de kJumpResetMm (el radar
 *     ha reasignado el hueco a otra persona: promediar seria inventar una
 *     posicion intermedia que nunca existio).
 *   - Retencion: un objetivo perdido se sigue mostrando holdMs (atenuado)
 *     para que una trama suelta sin deteccion no lo haga parpadear.
 *   - Estela acotada de kTrailLen puntos (buffer circular, sin heap).
 *
 * Espejo X: correccion de montaje. Se aplica al entrar, asi la TFT y la web
 * ven exactamente las mismas coordenadas.
 */
#ifndef RADAR_TRACKER_H
#define RADAR_TRACKER_H

#include <stdint.h>

#include "Ld2450Protocol.h"

constexpr uint8_t  kTrailLen       = 12;
constexpr int32_t  kJumpResetMm    = 800;
constexpr int32_t  kTrailMinStepMm = 40;

struct TrackerConfig {
    uint8_t  smoothing;   /* 0..3 */
    uint16_t holdMs;
    bool     mirrorX;
};

struct Track {
    bool     visible;      /* se dibuja (presente o retenido)          */
    bool     held;         /* perdido en la ultima trama, en retencion */
    int16_t  x, y;         /* mm filtrados                             */
    int16_t  rawX, rawY;   /* mm de la ultima trama (con espejo)       */
    int16_t  speed;        /* cm/s                                     */
    uint16_t resolution;
    uint32_t lastSeenMs;
    uint8_t  trailCount;
    uint8_t  trailHead;    /* siguiente posicion a escribir            */
    int16_t  trailX[kTrailLen];
    int16_t  trailY[kTrailLen];
    float    fx, fy;       /* estado del filtro                        */
};

/* Punto k de la estela, 0 = el mas antiguo, trailCount-1 = el mas reciente. */
void  trailPoint(const Track& t, uint8_t k, int16_t& x, int16_t& y);
float smoothingAlpha(uint8_t level);

class RadarTracker {
public:
    /* Ingiere una trama. Devuelve true si algo visible cambio. */
    bool update(const ld2450::DataFrame& f, uint32_t nowMs, const TrackerConfig& cfg);
    /* Caduca retenciones vencidas (llamar aunque no lleguen tramas). */
    bool expire(uint32_t nowMs, const TrackerConfig& cfg);
    void clear();

    const Track& track(uint8_t i) const { return tracks_[i]; }
    uint8_t presentCount() const;   /* detectados en la ultima trama */
    uint8_t visibleCount() const;   /* presentes + retenidos         */

private:
    Track tracks_[ld2450::kMaxTargets] = {};
};

#endif  // RADAR_TRACKER_H
