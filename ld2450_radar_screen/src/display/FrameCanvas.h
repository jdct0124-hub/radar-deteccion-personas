/*
 * FrameCanvas.h — Framebuffer RGB565 de pantalla completa + rectangulos sucios.
 *
 * Estrategia anti-parpadeo del radar (medida, no supuesta — ver DIAG):
 *   1. Cada fotograma se compone ENTERO en RAM (fondo + reticula + objetivos):
 *      el panel nunca ve un "borrar y luego pintar", que es lo que parpadea.
 *   2. Solo se envian por SPI los rectangulos que han cambiado: los de los
 *      objetivos del fotograma anterior (para borrarlos) y los del actual.
 *      Con 3 objetivos son unos pocos miles de pixeles en vez de 76 800.
 *
 * Memoria: 320*240*2 = 150 KB, en PSRAM (el N16R8 tiene 8 MB). Si no hay
 * PSRAM se intenta en RAM interna; si tampoco, allocate() devuelve false y
 * el radar avisa en pantalla en lugar de colgarse.
 *
 * Segunda copia (otros 150 KB, SOLO si hay PSRAM) con el fondo ya dibujado:
 * medido en placa, redibujar reticula y anillos costaba 7 ms (vista radar)
 * y 11 ms (completa) por fotograma; restaurar los rectangulos sucios desde
 * la copia cuesta una fraccion. Sin PSRAM no se reserva y el renderer vuelve
 * a redibujar el fondo (mas lento, mismo resultado).
 */
#ifndef FRAME_CANVAS_H
#define FRAME_CANVAS_H

#include <Adafruit_GFX.h>
#include <stdint.h>

struct Rect {
    int16_t x, y, w, h;
    bool    empty() const { return w <= 0 || h <= 0; }
    int32_t area() const { return empty() ? 0 : (int32_t)w * h; }
};

Rect rectUnion(const Rect& a, const Rect& b);
Rect rectClip(const Rect& r, const Rect& bounds);

class FrameCanvas : public GFXcanvas16 {
public:
    FrameCanvas(uint16_t w, uint16_t h) : GFXcanvas16(w, h, /*allocate=*/false) {}
    bool allocate();                     /* PSRAM -> interna -> false */
    bool ready() const { return getBuffer() != nullptr; }
    bool inPsram() const { return psram_; }
    void push(const Rect& r) const;      /* envia ese rectangulo al panel */

    bool hasBackground() const { return bg_ != nullptr; }
    void saveBackground(const Rect& r);      /* canvas -> copia de fondo */
    void restoreBackground(const Rect& r);   /* copia de fondo -> canvas */

private:
    void copyRect(uint16_t* dst, const uint16_t* src, const Rect& r);
    bool      psram_ = false;
    uint16_t* bg_ = nullptr;
};

FrameCanvas& frameCanvas();

#endif  // FRAME_CANVAS_H
