#include "TouchCalib.h"

#include <math.h>

namespace {

double det3(const double m[3][3]) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
           m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

/* Cramer sobre las ecuaciones normales (3x3, simetricas). */
bool solve3(const double m[3][3], const double v[3], double out[3]) {
    const double d = det3(m);
    if (fabs(d) < 1e-6 * (fabs(m[0][0]) + 1.0) * (fabs(m[1][1]) + 1.0)) return false;
    for (int k = 0; k < 3; k++) {
        double t[3][3];
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++) t[i][j] = (j == k) ? v[i] : m[i][j];
        out[k] = det3(t) / d;
    }
    return true;
}

}  // namespace

bool solveAffine(const RawPoint* raw, const ScreenPoint* scr, int n, Affine& out) {
    if (n < 3) return false;
    double m[3][3] = {}, vx[3] = {}, vy[3] = {};
    for (int i = 0; i < n; i++) {
        const double x = raw[i].x, y = raw[i].y;
        const double r[3] = {x, y, 1.0};
        for (int p = 0; p < 3; p++) {
            for (int q = 0; q < 3; q++) m[p][q] += r[p] * r[q];
            vx[p] += r[p] * scr[i].x;
            vy[p] += r[p] * scr[i].y;
        }
    }
    double cx[3], cy[3];
    if (!solve3(m, vx, cx) || !solve3(m, vy, cy)) return false;
    out = Affine{(float)cx[0], (float)cx[1], (float)cx[2], (float)cy[0], (float)cy[1], (float)cy[2]};
    return true;
}

void applyAffine(const Affine& m, int32_t rx, int32_t ry, float& sx, float& sy) {
    sx = m.a * rx + m.b * ry + m.c;
    sy = m.d * rx + m.e * ry + m.f;
}

bool plausibleAffine(const Affine& m) {
    const float v[6] = {m.a, m.b, m.c, m.d, m.e, m.f};
    for (float x : v) if (!isfinite(x)) return false;
    /* Un panel de ~3500 LSB sobre 320x240 px da |det| ~ 0.006. Se acepta un
     * margen amplio (x6 arriba y abajo) para paneles con otro recorrido. */
    const float det = fabsf(m.a * m.e - m.b * m.d);
    return det > 0.001f && det < 0.04f;
}

float maxResidualPx(const Affine& m, const RawPoint* raw, const ScreenPoint* scr, int n) {
    float worst = 0;
    for (int i = 0; i < n; i++) {
        float sx, sy;
        applyAffine(m, raw[i].x, raw[i].y, sx, sy);
        float e = sqrtf((sx - scr[i].x) * (sx - scr[i].x) + (sy - scr[i].y) * (sy - scr[i].y));
        if (e > worst) worst = e;
    }
    return worst;
}
