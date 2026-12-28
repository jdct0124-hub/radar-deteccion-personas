#include "RadarRenderer.h"

#include <math.h>
#include <stdio.h>

#include "../radar/Motion.h"
#include "Theme.h"

namespace {

constexpr float   kDeg2Rad      = 3.14159265f / 180.0f;
constexpr int     kArcStepDeg   = 3;
constexpr int32_t kFullPushPct  = 55;   /* sucio > 55 % -> enviar todo de una */

/* Version oscura de un color RGB565 (para estelas y halo). */
uint16_t dim(uint16_t c) {
    return (uint16_t)((c >> 1) & 0x7BEF);
}

void grow(Rect& r, int16_t x, int16_t y) {
    r = rectUnion(r, Rect{x, y, 1, 1});
}

}  // namespace

uint16_t trackColor(const Track& t) {
    if (t.held) return theme::HELD;
    switch (motionOf(t.speed)) {
        case Motion::APPROACHING: return theme::APPROACH;
        case Motion::RECEDING:    return theme::RECEDE;
        default:                  return theme::STILL;
    }
}

void RadarRenderer::configure(const Viewport& vp, bool fullscreen) {
    vp_ = vp;
    fullscreen_ = fullscreen;
    lastValid_ = false;
    for (Rect& r : prev_) r = Rect{0, 0, 0, 0};
}

bool RadarRenderer::sceneChanged(const RadarSnapshot& s, const SettingsData& st) const {
    return !lastValid_ || st.rangeMm != lastRange_ || s.link != lastLink_ ||
           s.info.simulated != lastSim_;
}

void RadarRenderer::drawBackground(FrameCanvas& c) {
    c.fillRect(vp_.x, vp_.y, vp_.w, vp_.h, theme::BG);
    const int16_t cx = geo_.cx, cy = geo_.cy, R = geo_.radius;

    /* arcos de distancia: uno por metro */
    const int rings = geo_.rangeMm / 1000;
    for (int k = 1; k <= rings; k++) {
        float r = (float)R * k / rings;
        int16_t px = 0, py = 0;
        for (int a = -kFovHalfDeg; a <= kFovHalfDeg; a += kArcStepDeg) {
            int16_t x = (int16_t)lroundf(cx + r * sinf(a * kDeg2Rad));
            int16_t y = (int16_t)lroundf(cy - r * cosf(a * kDeg2Rad));
            if (a > -kFovHalfDeg) c.drawLine(px, py, x, y, k == rings ? theme::EDGE : theme::GRID);
            px = x; py = y;
        }
        char lbl[6];
        snprintf(lbl, sizeof lbl, "%dm", k);
        c.setTextSize(1);
        c.setTextColor(theme::LABEL);
        c.setCursor(cx + 3, (int16_t)(cy - r + 2));
        c.print(lbl);
    }
    /* radiales cada 30 grados; los de +-60 marcan el FOV */
    for (int a = -kFovHalfDeg; a <= kFovHalfDeg; a += 30) {
        int16_t x = (int16_t)lroundf(cx + R * sinf(a * kDeg2Rad));
        int16_t y = (int16_t)lroundf(cy - R * cosf(a * kDeg2Rad));
        c.drawLine(cx, cy, x, y, abs(a) == kFovHalfDeg ? theme::EDGE : theme::GRID);
    }
    c.fillCircle(cx, cy, 3, theme::ACCENT);
}

Rect RadarRenderer::drawTrack(FrameCanvas& c, const Track& t, uint8_t id, const SettingsData& st) {
    const uint16_t col = trackColor(t);
    const int16_t  dot = fullscreen_ ? 6 : 5;
    int16_t px, py;
    bool inside = toScreen(geo_, t.x, t.y, px, py);
    Rect box = {(int16_t)(px - dot - 5), (int16_t)(py - dot - 5),
                (int16_t)(2 * dot + 11), (int16_t)(2 * dot + 11)};

    if (st.trails && t.trailCount >= 2) {
        int16_t lx = 0, ly = 0;
        for (uint8_t k = 0; k < t.trailCount; k++) {
            int16_t mx, my, sx, sy;
            trailPoint(t, k, mx, my);
            toScreen(geo_, mx, my, sx, sy);
            if (k > 0) c.drawLine(lx, ly, sx, sy, dim(col));
            grow(box, sx, sy);
            lx = sx; ly = sy;
        }
    }

    if (t.held || !inside) {
        c.drawCircle(px, py, dot, col);              /* hueco = retenido / fuera */
    } else {
        c.drawCircle(px, py, dot + 4, dim(col));     /* halo, como en la web */
        c.fillCircle(px, py, dot, col);
    }

    if (st.labels) {
        char l1[16], l2[16];
        float dist = sqrtf((float)t.x * t.x + (float)t.y * t.y) / 1000.0f;
        snprintf(l1, sizeof l1, "T%u %.2fm", (unsigned)id, dist);
        snprintf(l2, sizeof l2, "%+dcm/s", (int)t.speed);
        int16_t tx = px + dot + 6, ty = py - 7;
        const int16_t lw = 6 * 10;
        if (tx + lw > vp_.x + vp_.w) tx = px - dot - 6 - lw;   /* no salirse por la derecha */
        if (ty < vp_.y) ty = vp_.y;
        c.setTextSize(1);
        c.setTextColor(theme::TEXT);
        c.setCursor(tx, ty);
        c.print(l1);
        int16_t h = 8;
        if (fullscreen_) {
            c.setTextColor(col);
            c.setCursor(tx, ty + 9);
            c.print(l2);
            h = 17;
        }
        box = rectUnion(box, Rect{tx, ty, lw, h});
    }
    return box;
}

Rect RadarRenderer::drawLinkWarning(FrameCanvas& c, RadarLink link, bool simulated) {
    if (link == RadarLink::OK && !simulated) return Rect{0, 0, 0, 0};
    const char* msg = simulated ? "SIMULACION (no es el radar)"
                    : link == RadarLink::WAITING ? "RADAR: ESPERANDO DATOS" : "RADAR: SIN DATOS";
    c.setTextSize(1);
    c.setTextColor(simulated ? theme::WARN : theme::ERROR);
    c.setCursor(vp_.x + 4, vp_.y + 4);
    c.print(msg);
    return Rect{(int16_t)(vp_.x + 4), (int16_t)(vp_.y + 4), 6 * 28, 8};
}

bool RadarRenderer::render(const RadarSnapshot& s, const SettingsData& st, bool forceFull) {
    FrameCanvas& c = frameCanvas();
    if (!c.ready() || vp_.w <= 0) return false;

    const bool full = forceFull || sceneChanged(s, st);
    if (st.rangeMm != geo_.rangeMm || !lastValid_) geo_ = makeGeometry(vp_, st.rangeMm);
    const Rect bounds = {vp_.x, vp_.y, vp_.w, vp_.h};

    /* Fondo: con copia en PSRAM se dibuja solo cuando cambia y en cada
     * fotograma se restauran unicamente los rectangulos sucios (medido:
     * redibujarlo entero costaba 7-11 ms por fotograma). Sin copia, se
     * redibuja siempre. */
    if (full || !c.hasBackground()) {
        drawBackground(c);
        drawLinkWarning(c, s.link, s.info.simulated);
        c.saveBackground(bounds);
    } else {
        for (const Rect& r : prev_) c.restoreBackground(rectClip(r, bounds));
    }

    Rect now[ld2450::kMaxTargets] = {};
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        if (s.tracks[i].visible) now[i] = rectClip(drawTrack(c, s.tracks[i], (uint8_t)(i + 1), st), bounds);
    }

    /* Por hueco: el rectangulo viejo y el nuevo de un mismo objetivo casi
     * siempre se solapan; enviar su union evita mandar dos veces la zona
     * comun. Si estan lejos, se envian por separado. */
    Rect out[2 * ld2450::kMaxTargets];
    uint8_t n = 0;
    int32_t area = 0;
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        const Rect u = rectUnion(prev_[i], now[i]);
        if (u.area() <= prev_[i].area() + now[i].area()) { out[n++] = u; area += u.area(); }
        else { out[n++] = prev_[i]; out[n++] = now[i]; area += prev_[i].area() + now[i].area(); }
    }
    if (full || area * 100 > bounds.area() * kFullPushPct) {
        c.push(bounds);
    } else {
        for (uint8_t i = 0; i < n; i++) c.push(out[i]);
    }
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) prev_[i] = now[i];
    lastRange_ = st.rangeMm;
    lastLink_  = s.link;
    lastSim_   = s.info.simulated;
    lastValid_ = true;
    return true;
}
