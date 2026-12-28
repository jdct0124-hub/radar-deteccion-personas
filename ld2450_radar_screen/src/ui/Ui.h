/*
 * Ui.h — Gestor de pantallas de la HMI (corre en loopTask, core 1, prio 1).
 *
 *   HOME ──> RADAR ──(toque en el radar)──> PANTALLA COMPLETA ──(toque)──┐
 *     │        ^─────────────────────────────────────────────────────────┘
 *     ├──> AJUSTES ──> CALIBRAR TACTIL
 *     └──> DIAGNOSTICO
 *
 * "<" en la barra de estado vuelve al padre. Sin tactil, la misma navegacion
 * esta disponible por el monitor serie (h r f c d), ver Ui.cpp.
 */
#ifndef UI_H
#define UI_H

#include <stdint.h>

enum class ScreenId : uint8_t { HOME, RADAR, FULLSCREEN, CONFIG, DIAG, CALIB, COUNT };

class Screen {
public:
    virtual ~Screen() = default;
    virtual const char* title() const = 0;
    virtual ScreenId    parent() const { return ScreenId::HOME; }
    virtual bool        hasStatusBar() const { return true; }
    virtual void        enter() = 0;                  /* pinta todo */
    virtual void        update(uint32_t nowMs) = 0;   /* refresco incremental */
    virtual void        onTap(int16_t x, int16_t y) = 0;
    virtual void        onPress(int16_t, int16_t) {}  /* contacto mantenido */
    virtual void        leave() {}                    /* antes de cambiar de pantalla */
};

namespace ui {

void begin();     /* tras el arranque: entra en HOME */
void loop();      /* llamar continuamente desde loop() */
void go(ScreenId id);

}  // namespace ui

#endif  // UI_H
