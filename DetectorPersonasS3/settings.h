// Ajustes modificables en caliente (web) y persistidos en NVS.
// Patron: los lectores reciben COPIAS (settingsGet); solo settingsApply
// modifica el estado compartido, bajo mutex. Asi la tarea de vision y el
// servidor web nunca ven un struct a medio escribir.
#pragma once
#include <Arduino.h>

struct Settings {
  char     cameraUrl[160];
  uint32_t intervalMs;
  uint8_t  thresholdPct;   // 0..100
  bool     enabled;
};

// Carga desde NVS (o valores de config.h si no hay nada guardado).
void     settingsBegin();
// Copia atomica de los ajustes actuales.
Settings settingsGet();
// Valida, aplica y persiste. Devuelve false (y rellena err) si algo no es valido.
bool     settingsApply(const Settings& next, String* err = nullptr);
// Valida sin aplicar.
bool     settingsValidate(const Settings& s, String* err = nullptr);
