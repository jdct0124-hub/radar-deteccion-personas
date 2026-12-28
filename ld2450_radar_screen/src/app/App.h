/*
 * App.h — Secuencia de arranque y bucle principal.
 *
 *   TFT -> PSRAM/framebuffer -> tactil -> ajustes (NVS) -> radar -> WiFi -> HOME
 *
 * Ningun paso espera indefinidamente: cada componente que falla se muestra
 * en la pantalla de arranque (RADAR SIN DATOS, WIFI ERROR...) y el sistema
 * sigue con lo que tenga. Radar y WiFi se recuperan solos despues.
 */
#ifndef APP_H
#define APP_H

namespace app {

void setup();
void loop();

}  // namespace app

#endif  // APP_H
