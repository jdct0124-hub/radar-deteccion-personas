/*
 * StatusLed.h — LED RGB integrado (WS2812) con el color del objetivo mas
 * cercano: rojo se acerca, verde se aleja, amarillo quieto (los de la TFT y
 * la web). Atenuado si el objetivo esta en retencion; apagado si no hay
 * nadie o se pierde el radar.
 *
 * Pin: PIN_RGB_LED del core (variante esp32s3 = GPIO48). Algunas placas
 * S3 lo llevan en el 38: si no se enciende, cambia LED_RGB_PIN en Config.h.
 */
#ifndef STATUS_LED_H
#define STATUS_LED_H

#include "../radar/RadarModel.h"

namespace statusLed {

void begin();
/* Llamar a menudo (UI); limita la cadencia y solo escribe si cambia. */
void update(uint32_t nowMs);

}  // namespace statusLed

#endif  // STATUS_LED_H
