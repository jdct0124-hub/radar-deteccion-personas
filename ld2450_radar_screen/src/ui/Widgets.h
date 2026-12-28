/*
 * Widgets.h — Piezas minimas de la HMI: boton, barra de estado y filas de
 * texto. Todo se dibuja con fondo opaco, asi que actualizar un valor es
 * sobrescribirlo: sin borrar antes, sin parpadeo.
 */
#ifndef WIDGETS_H
#define WIDGETS_H

#include <stdint.h>

constexpr int16_t kStatusBarH = 22;
constexpr int16_t kBackW      = 34;    /* zona tactil de "<" en la barra */

struct Button {
    int16_t     x, y, w, h;
    const char* label;
    bool contains(int16_t px, int16_t py) const {
        return px >= x && px < x + w && py >= y && py < y + h;
    }
};

void drawButton(const Button& b, bool highlight = false, uint8_t size = 2);
void drawButtonLabel(const Button& b, const char* label, bool highlight = false, uint8_t size = 2);

/* Barra de estado: titulo + radar/WiFi/objetivos a la derecha. draw() la
 * pinta entera; refresh() solo reescribe lo que haya cambiado. */
namespace statusBar {
void draw(const char* title, bool back);
void refresh(bool force = false);
bool backHit(int16_t x, int16_t y);
}

/* "1:23:45" o "3d 04:05" */
void formatUptime(uint32_t seconds, char* out, uint8_t cap);

#endif  // WIDGETS_H
