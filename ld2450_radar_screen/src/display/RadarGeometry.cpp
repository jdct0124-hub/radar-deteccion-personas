#include "RadarGeometry.h"

#include <math.h>

namespace {
constexpr int16_t kMarginPx = 4;
}

RadarGeometry makeGeometry(const Viewport& vp, uint16_t rangeMm) {
    RadarGeometry g;
    g.vp      = vp;
    g.rangeMm = rangeMm ? rangeMm : 1;
    g.cx      = (int16_t)(vp.x + vp.w / 2);
    g.cy      = (int16_t)(vp.y + vp.h - kMarginPx);
    float sinFov = sinf((float)kFovHalfDeg * 3.14159265f / 180.0f);
    float byH    = (float)(vp.h - 2 * kMarginPx);
    float byW    = (float)(vp.w / 2 - kMarginPx) / sinFov;
    g.radius  = (int16_t)(byH < byW ? byH : byW);
    g.pxPerMm = (float)g.radius / (float)g.rangeMm;
    return g;
}

bool toScreen(const RadarGeometry& g, int32_t xMm, int32_t yMm, int16_t& px, int16_t& py) {
    long sx = g.cx + lroundf((float)xMm * g.pxPerMm);
    long sy = g.cy - lroundf((float)yMm * g.pxPerMm);
    const long x0 = g.vp.x, x1 = g.vp.x + g.vp.w - 1;
    const long y0 = g.vp.y, y1 = g.vp.y + g.vp.h - 1;
    bool inside = sx >= x0 && sx <= x1 && sy >= y0 && sy <= y1;
    px = (int16_t)(sx < x0 ? x0 : (sx > x1 ? x1 : sx));
    py = (int16_t)(sy < y0 ? y0 : (sy > y1 ? y1 : sy));
    return inside;
}
