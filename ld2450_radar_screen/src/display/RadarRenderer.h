/*
 * RadarRenderer.h — Dibuja el radar en el FrameCanvas y envia al panel solo
 * los rectangulos que han cambiado. Lo usan la vista RADAR (viewport parcial)
 * y PANTALLA COMPLETA (viewport 320x240): mismo codigo, distinta geometria.
 */
#ifndef RADAR_RENDERER_H
#define RADAR_RENDERER_H

#include <stdint.h>

#include "../radar/RadarModel.h"
#include "../storage/SettingsData.h"
#include "FrameCanvas.h"
#include "RadarGeometry.h"

/* Color de un objetivo (mismo criterio que el LED RGB, ver Motion.h). */
uint16_t trackColor(const Track& t);

class RadarRenderer {
public:
    void configure(const Viewport& vp, bool fullscreen);
    /* forceFull: reenvia el viewport entero (al entrar en la vista o si
     * cambia algo del fondo). Devuelve false si no hay framebuffer. */
    bool render(const RadarSnapshot& s, const SettingsData& st, bool forceFull);

private:
    void drawBackground(FrameCanvas& c);
    Rect drawTrack(FrameCanvas& c, const Track& t, uint8_t id, const SettingsData& st);
    Rect drawLinkWarning(FrameCanvas& c, RadarLink link, bool simulated);
    bool sceneChanged(const RadarSnapshot& s, const SettingsData& st) const;

    Viewport      vp_ = {0, 0, 0, 0};
    RadarGeometry geo_ = {};
    bool          fullscreen_ = false;
    Rect          prev_[ld2450::kMaxTargets] = {};   /* por hueco del radar */
    /* lo que, si cambia, obliga a reenviar el fondo completo */
    uint16_t      lastRange_ = 0;
    RadarLink     lastLink_ = RadarLink::WAITING;
    bool          lastValid_ = false;
    bool          lastSim_ = false;
};

#endif  // RADAR_RENDERER_H
