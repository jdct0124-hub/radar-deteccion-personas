/*
 * RadarModel.h — Estado central del radar, compartido por TFT y web.
 *
 *     LD2450 -> RadarTask -> RadarModel --snapshot()--> UI (TFT)
 *                                       \--snapshot()--> NetTask (/data, /api)
 *
 * Un solo escritor (RadarTask) y lectores que piden una COPIA (snapshot)
 * bajo un spinlock. La copia es de ~400 B: microsegundos con el lock tomado,
 * y despues cada lector trabaja sin bloquear a nadie. Nada de punteros al
 * interior del modelo, asi que no hay carreras posibles.
 */
#ifndef RADAR_MODEL_H
#define RADAR_MODEL_H

#include <stdint.h>

#include "Ld2450Protocol.h"
#include "RadarTracker.h"

enum class RadarLink : uint8_t {
    WAITING,   /* aun no ha llegado ninguna trama desde el arranque */
    OK,        /* trama valida hace menos de RADAR_STALE_MS          */
    STALE,     /* llegaron tramas, pero ya no                        */
};

struct RadarStats {
    uint32_t bytesIn;
    uint32_t dataFrames;
    uint32_t ackFrames;
    uint32_t badFrames;
    uint32_t discardedBytes;
    uint32_t uartErrors;     /* desbordes/errores que reporta el driver */
    uint32_t uartReopens;    /* recuperaciones por silencio prolongado  */
    uint16_t fpsX10;         /* tramas/s x10 (ventana de 1 s)           */
    uint32_t lastFrameMs;
};

enum class RadarCmdState : uint8_t { IDLE, BUSY, OK, NO_REPLY };

struct RadarInfo {
    char          firmware[20];    /* "" si no se ha podido leer        */
    int8_t        trackingMode;    /* 1 uno, 2 multi, -1 desconocido    */
    RadarCmdState cmdState;        /* resultado del ultimo comando      */
    bool          simulated;       /* datos sinteticos (modo prueba)    */
};

struct RadarSnapshot {
    Track       tracks[ld2450::kMaxTargets];
    uint8_t     present;    /* detectados en la ultima trama */
    uint8_t     visible;    /* presentes + retenidos         */
    uint32_t    seq;        /* cambia con cualquier cambio visible */
    RadarLink   link;
    RadarStats  stats;
    RadarInfo   info;
};

namespace radarModel {

void begin();

/* --- escritura (solo RadarTask) --- */
void ingest(const ld2450::DataFrame& f, uint32_t nowMs, const TrackerConfig& cfg);
void tick(uint32_t nowMs, const TrackerConfig& cfg);      /* caducidad + enlace */
void clearTracks();
void setStats(const RadarStats& s);
void setFirmware(const char* fw);
void setTrackingMode(int8_t mode);
void setCmdState(RadarCmdState st);
void setSimulated(bool on);

/* --- lectura (cualquier tarea) --- */
void     snapshot(RadarSnapshot& out);
uint32_t seq();

const char* linkName(RadarLink l);

}  // namespace radarModel

#endif  // RADAR_MODEL_H
