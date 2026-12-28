/*
 * Touch.h — Tactil resistivo XPT2046 del modulo ILI9341 (bus SPI compartido).
 *
 * Portado del driver de Calculadora_S3 (probado en este mismo modulo):
 *   - Deteccion ESTRICTA: 8 lecturas en reposo que deben ser repetibles. Un
 *     MISO al aire da valores dispersos y se rechaza (sin toques fantasma).
 *   - Contacto por PRESION (Z1/Z2) leida por SPI, no por T_IRQ: ese pin se
 *     deja cableado pero no se lee (en la placa original flotaba).
 *   - Cada lectura abre su transaccion a 2 MHz; la TFT va a 40 MHz.
 *   - Mediana de 5 muestras contra el ruido del panel resistivo.
 *
 * Solo se llama desde la tarea de UI, la misma que dibuja: el bus SPI nunca
 * lo usan dos tareas a la vez.
 */
#ifndef TOUCH_H
#define TOUCH_H

#include <stdint.h>

#include "TouchCalib.h"

namespace touch {

struct Event {
    int16_t x = 0, y = 0;   /* pixeles de pantalla (rotacion 1) */
    bool    down = false;   /* apoyado ahora                    */
    bool    tap  = false;   /* true UNA vez, al levantar        */
};

bool   begin();             /* false = no hay tactil (no es un error) */
bool   available();
bool   poll(Event& e);      /* llamar a menudo; limita a ~50 Hz por dentro */
bool   readRaw(int16_t& rx, int16_t& ry, int16_t* z = nullptr);

/* Calibracion afin (ver TouchCalib.h). apply() solo cambia la RAM, para
 * poder probarla antes de guardar; save() la escribe en NVS. */
Affine calibration();
Affine defaultCalibration();
bool   applyCalibration(const Affine& m);   /* false si no es plausible */
bool   saveCalibration();

}  // namespace touch

#endif  // TOUCH_H
