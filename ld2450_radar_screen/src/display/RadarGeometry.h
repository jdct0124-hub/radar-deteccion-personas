/*
 * RadarGeometry.h — Proyeccion mm -> pixel del abanico del radar (puro).
 *
 * El sensor queda abajo en el centro del viewport y el abanico de +-60 grados
 * (FOV fisico del LD2450) se dimensiona para caber ENTERO: el radio lo limita
 * el alto o el semiancho / sin(60), lo que sea menor. En 320x240 eso da
 * 180 px a pantalla completa, frente a 134 px que daria en vertical.
 */
#ifndef RADAR_GEOMETRY_H
#define RADAR_GEOMETRY_H

#include <stdint.h>

constexpr int kFovHalfDeg = 60;

struct Viewport {
    int16_t x, y, w, h;
};

struct RadarGeometry {
    Viewport vp;
    int16_t  cx, cy;     /* sensor, en coordenadas de pantalla */
    int16_t  radius;     /* px que corresponden a rangeMm      */
    uint16_t rangeMm;
    float    pxPerMm;
};

RadarGeometry makeGeometry(const Viewport& vp, uint16_t rangeMm);

/* Proyecta; devuelve false si el punto cae fuera del viewport (px/py se
 * recortan igualmente al borde para poder dibujar un indicador). */
bool toScreen(const RadarGeometry& g, int32_t xMm, int32_t yMm, int16_t& px, int16_t& py);

#endif  // RADAR_GEOMETRY_H
