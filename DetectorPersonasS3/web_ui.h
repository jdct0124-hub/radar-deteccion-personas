// Servidor web: pagina de estado + API JSON + imagenes de depuracion.
//   GET  /                  pagina
//   GET  /api/status        estado completo (JSON)
//   POST /api/config        url, interval, threshold, enabled (form-urlencoded)
//   POST /api/reset         pone a cero los contadores
//   GET  /frame.jpg         ultimo frame recibido
//   GET  /model_input.bmp   lo que "ve" el modelo (96x96 gris)
#pragma once
#include <Arduino.h>

void webBegin(uint16_t port);
void webLoop();   // llamar desde loop()
