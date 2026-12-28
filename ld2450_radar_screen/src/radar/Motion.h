/*
 * Motion.h — Clasificacion del movimiento de un objetivo (puro, sin Arduino).
 *
 * El LD2450 da velocidad RADIAL (cm/s, < 0 = se acerca). Una persona quieta
 * no da 0 exacto: oscila unos cm/s alrededor de cero. Sin zona muerta, el
 * color (TFT y LED) saltaria entre "quieto" y "acerca/aleja" sin parar.
 * Una sola definicion para TFT y LED, para que siempre coincidan.
 */
#ifndef MOTION_H
#define MOTION_H

#include <stdint.h>

#include "RadarTracker.h"

constexpr int16_t kStillSpeedCmS = 5;

enum class Motion : uint8_t { APPROACHING, RECEDING, STILL };

Motion motionOf(int16_t speedCmS);

/* Objetivo que representa el LED: el presente mas cercano; si no hay
 * ninguno presente, el retenido mas cercano; -1 si no hay nada visible. */
int8_t ledTargetIndex(const Track* tracks, uint8_t n);

#endif  // MOTION_H
