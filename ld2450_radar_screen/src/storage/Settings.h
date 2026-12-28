/*
 * Settings.h — Ajustes compartidos por TFT, web y radar, con persistencia NVS.
 *
 * Politica de escritura en flash: los cambios se aplican EN RAM al momento
 * (TFT y web los ven en su siguiente refresco gracias a revision()), pero a
 * NVS solo se escribe con save() explicito — boton GUARDAR en la TFT o
 * save=1 en la API. Asi pulsar +/- veinte veces no son veinte escrituras.
 *
 * En NVS se guarda un blob {magic, version, datos, checksum}. Si falla
 * cualquiera de las tres comprobaciones (o los datos no pasan sanitize), se
 * arranca con valores por defecto y loadStatus() lo dice.
 */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdint.h>

#include "SettingsData.h"

namespace settings {

enum class LoadResult : uint8_t { OK, FIRST_BOOT, CORRUPT, NVS_ERROR };

LoadResult   begin();
SettingsData get();                        /* copia */
void         set(const SettingsData& s);   /* sanea; solo RAM */
bool         save();                       /* RAM -> NVS si hay cambios */
void         revert();                     /* RAM <- ultimo guardado */
void         resetDefaults();              /* RAM <- defaults (sin guardar) */
bool         dirty();                      /* RAM != NVS */
uint32_t     revision();                   /* cambia con cada set() efectivo */
const char*  loadResultName(LoadResult r);

}  // namespace settings

#endif  // SETTINGS_H
