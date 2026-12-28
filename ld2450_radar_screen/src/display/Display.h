/*
 * Display.h — ILI9341 2.8" (240x320) por SPI con Adafruit_ILI9341.
 *
 * Por que esta libreria y no TFT_eSPI/LovyanGFX: es la que ya mueve ESTE
 * modulo en la calculadora S3 (mismo pinout, 40 MHz, convive con el XPT2046
 * en el mismo bus). El cuello de botella aqui no es la libreria sino cuantos
 * pixeles se envian, y eso lo resuelve el framebuffer + rectangulos sucios
 * (FrameCanvas). TFT_eSPI exigiria configurar su User_Setup global, que
 * comparten todos los sketches de la carpeta libraries/.
 */
#ifndef DISPLAY_H
#define DISPLAY_H

#include <Adafruit_ILI9341.h>
#include <stdint.h>

namespace display {

/* Inicializa SPI y panel. Devuelve true si el ILI9341 contesta por MISO
 * (RDMODE distinto de 0x00/0xFF). Si no contesta se sigue usando: hay
 * modulos que no cablean SDO y aun asi pintan bien. */
bool begin();
Adafruit_ILI9341& tft();
uint8_t modeRegister();

/* Envia un rectangulo de un framebuffer RGB565 (ancho bufW) al panel. */
void pushRect(const uint16_t* buf, int16_t bufW, int16_t x, int16_t y, int16_t w, int16_t h);

/* Texto con fondo opaco (sin parpadeo) recortado/relleno a `width` px. */
void text(int16_t x, int16_t y, const char* s, uint16_t fg, uint16_t bg,
          uint8_t size = 1, int16_t width = 0);

}  // namespace display

#endif  // DISPLAY_H
