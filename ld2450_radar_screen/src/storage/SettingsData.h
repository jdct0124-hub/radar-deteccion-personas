/*
 * SettingsData.h — Parametros persistentes y su validacion (puro).
 *
 * Unica fuente de verdad de rangos y valores por defecto: la TFT, la API web
 * y la carga desde NVS pasan todas por sanitize(), asi que un valor fuera de
 * rango (NVS corrupta, POST malicioso) nunca llega al resto del sistema.
 */
#ifndef SETTINGS_DATA_H
#define SETTINGS_DATA_H

#include <stdint.h>

constexpr uint16_t kRangeMinMm   = 2000;
constexpr uint16_t kRangeMaxMm   = 6000;   /* alcance fisico del LD2450 */
constexpr uint16_t kRangeStepMm  = 1000;
constexpr uint8_t  kSmoothingMax = 3;
constexpr uint16_t kHoldMaxMs    = 2000;
constexpr uint16_t kHoldStepMs   = 100;

struct SettingsData {
    uint16_t rangeMm;      /* alcance mostrado (TFT y web)        */
    uint8_t  smoothing;    /* 0 off, 1 bajo, 2 medio, 3 alto      */
    uint16_t holdMs;       /* retencion de objetivo perdido       */
    bool     trails;       /* estelas en el radar                 */
    bool     labels;       /* ID + distancia junto a cada punto   */
    bool     mirrorX;      /* radar montado al reves              */
    bool     wifiEnabled;  /* punto de acceso + web               */
};

SettingsData defaultSettings();
SettingsData sanitize(const SettingsData& in);   /* devuelve copia valida */
bool isValid(const SettingsData& s);
bool sameSettings(const SettingsData& a, const SettingsData& b);

const char* smoothingName(uint8_t level);

#endif  // SETTINGS_DATA_H
