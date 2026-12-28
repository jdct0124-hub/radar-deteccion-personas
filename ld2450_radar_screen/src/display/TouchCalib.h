/*
 * TouchCalib.h — Calibracion afin del tactil resistivo (pura, sin Arduino).
 *
 *     sx = a*rx + b*ry + c
 *     sy = d*rx + e*ry + f
 *
 * Seis coeficientes cubren cualquier combinacion de escala, desplazamiento,
 * ejes intercambiados, espejo e incluso un panel ligeramente girado. Por eso
 * no hace falta saber de antemano como esta montado el XPT2046 (la
 * calibracion de 2 puntos con swap/invert fijos de la calculadora dejaba el
 * eje X espejado en este modulo: AJUSTES y DIAGNOSTICO se intercambiaban).
 *
 * Se resuelve por minimos cuadrados con N >= 3 puntos (se usan 5): el punto
 * extra promedia el ruido del panel y permite medir el error residual.
 */
#ifndef TOUCH_CALIB_H
#define TOUCH_CALIB_H

#include <stdint.h>

struct RawPoint    { int16_t x, y; };   /* ADC de 12 bits */
struct ScreenPoint { int16_t x, y; };   /* pixeles        */

struct Affine {
    float a, b, c;   /* sx */
    float d, e, f;   /* sy */
};

bool  solveAffine(const RawPoint* raw, const ScreenPoint* scr, int n, Affine& out);
void  applyAffine(const Affine& m, int32_t rx, int32_t ry, float& sx, float& sy);
/* Descarta matrices corruptas o absurdas (NVS danada, toques fallidos). */
bool  plausibleAffine(const Affine& m);
float maxResidualPx(const Affine& m, const RawPoint* raw, const ScreenPoint* scr, int n);

#endif  // TOUCH_CALIB_H
