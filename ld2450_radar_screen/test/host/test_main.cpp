/*
 * Tests de host (PC) de los modulos puros del firmware: no dependen de
 * Arduino ni de FreeRTOS, asi que se compilan con cualquier C++17.
 *
 *   sh test/host/run_tests.sh        (usa $CXX, o g++/clang++/zig c++)
 *
 * Cubren lo que mas facil se rompe sin hardware delante: la resincronizacion
 * del parser ante bytes basura y tramas truncadas, el decodificado de signo
 * del LD2450, el filtro/retencion del tracker, la saneacion de ajustes y la
 * proyeccion mm -> pixel.
 */
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../../src/radar/Ld2450Protocol.h"
#include "../../src/radar/RadarTracker.h"
#include "../../src/radar/Motion.h"
#include "../../src/storage/SettingsData.h"
#include "../../src/display/RadarGeometry.h"
#include "../../src/display/TouchCalib.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(c) do { if (c) { ++g_pass; } else { ++g_fail; \
    std::printf("  FALLO %s:%d  %s\n", __FILE__, __LINE__, #c); } } while (0)
#define CHECK_EQ(a, b) do { long long _a = (long long)(a), _b = (long long)(b); \
    if (_a == _b) { ++g_pass; } else { ++g_fail; \
    std::printf("  FALLO %s:%d  %s == %s  (%lld vs %lld)\n", __FILE__, __LINE__, \
                #a, #b, _a, _b); } } while (0)

using namespace ld2450;

/* ── utilidades ─────────────────────────────────────────────────────── */

/* Codifica como el LD2450: bit15 = 1 -> positivo, 0 -> negativo. */
static void putSigned(uint8_t* p, int v) {
    uint16_t mag = (uint16_t)(v < 0 ? -v : v) & 0x7FFF;
    uint16_t raw = v >= 0 ? (uint16_t)(mag | 0x8000) : mag;
    p[0] = raw & 0xFF; p[1] = raw >> 8;
}

struct T { int x, y, v, res; };

static std::vector<uint8_t> dataFrame(T a, T b = {0,0,0,0}, T c = {0,0,0,0}) {
    std::vector<uint8_t> f = {0xAA, 0xFF, 0x03, 0x00};
    for (const T& t : {a, b, c}) {
        uint8_t s[8];
        bool empty = !t.x && !t.y && !t.v && !t.res;
        if (empty) { std::memset(s, 0, 8); }
        else {
            putSigned(s, t.x); putSigned(s + 2, t.y); putSigned(s + 4, t.v);
            s[6] = t.res & 0xFF; s[7] = t.res >> 8;
        }
        f.insert(f.end(), s, s + 8);
    }
    f.push_back(0x55); f.push_back(0xCC);
    return f;
}

struct Recorder : ParserSink {
    std::vector<DataFrame> data;
    std::vector<AckFrame>  acks;
    void onDataFrame(const DataFrame& d) override { data.push_back(d); }
    void onAckFrame(const AckFrame& a) override { acks.push_back(a); }
};

static void feedAll(Parser& p, Recorder& r, const std::vector<uint8_t>& v) {
    p.feed(v.data(), v.size(), r);
}

/* ── protocolo ──────────────────────────────────────────────────────── */

static void test_decode_sign() {
    std::puts("decodeSigned");
    CHECK_EQ(decodeSigned(0x0E, 0x03), -782);          /* bit15=0 -> negativo */
    CHECK_EQ(decodeSigned(0xB1, 0x86), 1713);          /* 0x86B1 & 0x7FFF     */
    CHECK_EQ(decodeSigned(0x00, 0x80), 0);
    CHECK_EQ(decodeSigned(0x00, 0x00), 0);
    CHECK_EQ(decodeUnsigned(0x68, 0x01), 360);
}

static void test_single_frame() {
    std::puts("trama de datos completa");
    Parser p; Recorder r;
    feedAll(p, r, dataFrame({-782, 1713, -16, 360}));
    CHECK_EQ(r.data.size(), 1);
    const RawTarget& t = r.data[0].targets[0];
    CHECK(t.active);
    CHECK_EQ(t.x, -782); CHECK_EQ(t.y, 1713); CHECK_EQ(t.speed, -16);
    CHECK_EQ(t.resolution, 360);
    CHECK(!r.data[0].targets[1].active);
    CHECK(!r.data[0].targets[2].active);
    CHECK_EQ(p.stats().dataFrames, 1);
}

static void test_byte_by_byte_and_garbage() {
    std::puts("byte a byte + basura entre tramas");
    Parser p; Recorder r;
    std::vector<uint8_t> s = {0x13, 0xAA, 0xAA, 0xFF, 0x03};   /* basura y cabecera a medias */
    auto f1 = dataFrame({100, 2000, 5, 320});
    auto f2 = dataFrame({-50, 900, 0, 320}, {300, 3000, -20, 320});
    s.insert(s.end(), f1.begin(), f1.end());
    s.push_back(0x55); s.push_back(0x00);
    s.insert(s.end(), f2.begin(), f2.end());
    for (uint8_t b : s) p.feed(&b, 1, r);
    CHECK_EQ(r.data.size(), 2);
    CHECK_EQ(r.data[0].targets[0].x, 100);
    CHECK_EQ(r.data[1].targets[1].y, 3000);
    CHECK(p.stats().discardedBytes >= 5);
}

static void test_truncated_frame_recovers_next() {
    std::puts("trama truncada no se come la siguiente");
    Parser p; Recorder r;
    auto f1 = dataFrame({100, 2000, 5, 320});
    auto f2 = dataFrame({-400, 1500, 0, 320});
    std::vector<uint8_t> s(f1.begin(), f1.begin() + 17);       /* se pierden 13 bytes */
    s.insert(s.end(), f2.begin(), f2.end());
    feedAll(p, r, s);
    CHECK_EQ(r.data.size(), 1);
    CHECK_EQ(r.data[0].targets[0].x, -400);
    CHECK(p.stats().badFrames >= 1);
}

static void test_bad_tail_rejected() {
    std::puts("cola incorrecta se descarta");
    Parser p; Recorder r;
    auto f = dataFrame({1, 1000, 0, 320});
    f[29] = 0xCD;
    feedAll(p, r, f);
    CHECK_EQ(r.data.size(), 0);
    CHECK_EQ(p.stats().badFrames, 1);
}

static void test_ack_frames() {
    std::puts("tramas ACK (version y modo)");
    Parser p; Recorder r;
    /* ACK de lectura de version: cmd A0 01, estado 00 00, tipo 00 01,
     * version 01 02 22 06 23 01 -> "V2.01.01230622" (formato de ESPHome:
     * v[1].v[0].v[5]v[4]v[3]v[2]) */
    std::vector<uint8_t> ver = {0xFD, 0xFC, 0xFB, 0xFA, 0x0C, 0x00,
                                0xA0, 0x01, 0x00, 0x00, 0x00, 0x01,
                                0x01, 0x02, 0x22, 0x06, 0x23, 0x01,
                                0x04, 0x03, 0x02, 0x01};
    std::vector<uint8_t> mode = {0xFD, 0xFC, 0xFB, 0xFA, 0x06, 0x00,
                                 0x91, 0x01, 0x00, 0x00, 0x02, 0x00,
                                 0x04, 0x03, 0x02, 0x01};
    auto data = dataFrame({10, 500, 0, 320});
    std::vector<uint8_t> s;
    s.insert(s.end(), ver.begin(), ver.end());
    s.insert(s.end(), data.begin(), data.end());
    s.insert(s.end(), mode.begin(), mode.end());
    feedAll(p, r, s);
    CHECK_EQ(r.acks.size(), 2);
    CHECK_EQ(r.data.size(), 1);
    CHECK_EQ(r.acks[0].command, cmd::READ_FIRMWARE);
    CHECK(r.acks[0].ok);
    char buf[24];
    CHECK(formatFirmwareVersion(r.acks[0], buf, sizeof buf));
    CHECK(std::strcmp(buf, "V2.01.01230622") == 0);
    CHECK_EQ(trackingModeFromAck(r.acks[1]), 2);
}

static void test_ack_absurd_length() {
    std::puts("ACK con longitud absurda no bloquea el parser");
    Parser p; Recorder r;
    std::vector<uint8_t> s = {0xFD, 0xFC, 0xFB, 0xFA, 0xFF, 0x7F};
    auto d = dataFrame({20, 800, 0, 320});
    s.insert(s.end(), d.begin(), d.end());
    feedAll(p, r, s);
    CHECK_EQ(r.data.size(), 1);
    CHECK_EQ(r.acks.size(), 0);
}

static void test_large_burst() {
    std::puts("rafaga mayor que el buffer interno");
    Parser p; Recorder r;
    std::vector<uint8_t> s;
    for (int i = 0; i < 20; i++) {
        auto f = dataFrame({i, 1000 + i, 0, 320});
        s.insert(s.end(), f.begin(), f.end());
    }
    feedAll(p, r, s);
    CHECK_EQ(r.data.size(), 20);
    CHECK_EQ(r.data[19].targets[0].y, 1019);
}

static void test_build_command() {
    std::puts("buildCommand");
    uint8_t out[32];
    const uint8_t val[2] = {0x01, 0x00};
    size_t n = buildCommand(cmd::ENABLE_CONFIG, val, 2, out, sizeof out);
    const uint8_t expect[] = {0xFD, 0xFC, 0xFB, 0xFA, 0x04, 0x00, 0xFF, 0x00,
                              0x01, 0x00, 0x04, 0x03, 0x02, 0x01};
    CHECK_EQ(n, sizeof expect);
    CHECK(std::memcmp(out, expect, sizeof expect) == 0);
    CHECK_EQ(buildCommand(cmd::RESTART, nullptr, 0, out, 5), 0);  /* no cabe */
}

/* ── tracker ────────────────────────────────────────────────────────── */

static DataFrame frameOf(T a, T b = {0,0,0,0}) {
    Parser p; Recorder r;
    feedAll(p, r, dataFrame(a, b));
    return r.data.at(0);
}

static void test_tracker_smoothing_and_hold() {
    std::puts("tracker: EMA, salto, retencion y caducidad");
    TrackerConfig cfg{/*smoothing=*/2, /*holdMs=*/300, /*mirrorX=*/false};
    RadarTracker tr;
    CHECK(tr.update(frameOf({0, 1000, 0, 320}), 0, cfg));
    CHECK_EQ(tr.track(0).x, 0);
    CHECK_EQ(tr.track(0).y, 1000);
    CHECK_EQ(tr.presentCount(), 1);

    tr.update(frameOf({0, 1100, 0, 320}), 100, cfg);
    int y = tr.track(0).y;
    CHECK(y > 1000 && y < 1100);                 /* suavizado, no salta */
    CHECK_EQ(tr.track(0).rawY, 1100);

    tr.update(frameOf({2500, 4000, 0, 320}), 200, cfg);
    CHECK_EQ(tr.track(0).y, 4000);               /* salto grande -> reinicia */
    CHECK_EQ(tr.track(0).trailCount, 1);

    tr.update(frameOf({0, 0, 0, 0}), 300, cfg);   /* se pierde */
    CHECK(tr.track(0).visible);
    CHECK(tr.track(0).held);
    CHECK_EQ(tr.presentCount(), 0);
    CHECK_EQ(tr.visibleCount(), 1);
    CHECK(!tr.expire(500, cfg));                 /* aun dentro de 300 ms */
    CHECK(tr.expire(601, cfg));
    CHECK(!tr.track(0).visible);
    CHECK_EQ(tr.visibleCount(), 0);
}

static void test_tracker_no_hold_and_mirror() {
    std::puts("tracker: sin retencion + espejo X");
    TrackerConfig cfg{0, 0, true};
    RadarTracker tr;
    tr.update(frameOf({-700, 1500, 3, 320}, {200, 2000, 0, 320}), 0, cfg);
    CHECK_EQ(tr.track(0).x, 700);
    CHECK_EQ(tr.track(0).rawX, 700);
    CHECK_EQ(tr.track(1).x, -200);
    tr.update(frameOf({-700, 1500, 3, 320}), 100, cfg);
    CHECK(!tr.track(1).visible);                 /* hold 0 -> desaparece ya */
}

static void test_tracker_trail_bounded() {
    std::puts("tracker: estela acotada");
    TrackerConfig cfg{0, 300, false};
    RadarTracker tr;
    for (int i = 0; i < 40; i++)
        tr.update(frameOf({i * 60, 1000 + i * 60, 0, 320}), (uint32_t)i * 100, cfg);
    CHECK_EQ(tr.track(0).trailCount, kTrailLen);
    int16_t x, yy;
    trailPoint(tr.track(0), kTrailLen - 1, x, yy);   /* el mas reciente */
    CHECK_EQ(x, 39 * 60);
    trailPoint(tr.track(0), 0, x, yy);               /* el mas antiguo  */
    CHECK_EQ(x, (40 - kTrailLen) * 60);
}

/* ── ajustes ────────────────────────────────────────────────────────── */

static void test_settings_sanitize() {
    std::puts("ajustes: defaults y saneado");
    SettingsData d = defaultSettings();
    CHECK(isValid(d));
    SettingsData bad = d;
    bad.rangeMm = 9000; bad.smoothing = 7; bad.holdMs = 4321;
    CHECK(!isValid(bad));
    SettingsData s = sanitize(bad);
    CHECK(isValid(s));
    CHECK_EQ(s.rangeMm, kRangeMaxMm);
    CHECK_EQ(s.smoothing, kSmoothingMax);
    CHECK_EQ(s.holdMs, kHoldMaxMs);
    CHECK_EQ(bad.rangeMm, 9000);                 /* el original no se toca */
    SettingsData odd = d; odd.rangeMm = 3400; odd.holdMs = 260;
    SettingsData o = sanitize(odd);
    CHECK_EQ(o.rangeMm, 3000);                   /* redondea al paso */
    CHECK_EQ(o.holdMs, 300);
}

/* ── geometria ──────────────────────────────────────────────────────── */

static void test_geometry() {
    std::puts("geometria radar");
    Viewport full{0, 0, 320, 240};
    RadarGeometry g = makeGeometry(full, 6000);
    CHECK_EQ(g.cx, 160);
    CHECK(g.radius > 170 && g.radius <= 184);
    /* el borde del FOV a alcance maximo debe caber dentro del viewport */
    int16_t px, py;
    toScreen(g, (int32_t)(6000 * std::sin(60 * M_PI / 180)),
                (int32_t)(6000 * std::cos(60 * M_PI / 180)), px, py);
    CHECK(px >= 0 && px < 320 && py >= 0 && py < 240);
    toScreen(g, 0, 6000, px, py);
    CHECK_EQ(px, 160);
    CHECK_EQ(py, g.cy - g.radius);
    toScreen(g, 0, 0, px, py);
    CHECK_EQ(py, g.cy);
    Viewport small{0, 22, 320, 154};
    RadarGeometry s = makeGeometry(small, 3000);
    CHECK(s.cy < 22 + 154 && s.cy > 22 + 140);
    CHECK(s.radius < g.radius);
}

/* ── movimiento / LED ───────────────────────────────────────────────── */

static void test_motion_and_led_target() {
    std::puts("movimiento con zona muerta + objetivo del LED");
    CHECK(motionOf(-40) == Motion::APPROACHING);
    CHECK(motionOf(25) == Motion::RECEDING);
    CHECK(motionOf(0) == Motion::STILL);
    CHECK(motionOf(kStillSpeedCmS) == Motion::STILL);
    CHECK(motionOf(-kStillSpeedCmS) == Motion::STILL);
    CHECK(motionOf(kStillSpeedCmS + 1) == Motion::RECEDING);

    Track t[3] = {};
    CHECK_EQ(ledTargetIndex(t, 3), -1);                 /* nadie */
    t[0].visible = true; t[0].x = 0; t[0].y = 3000;
    t[2].visible = true; t[2].x = 500; t[2].y = 1200;
    CHECK_EQ(ledTargetIndex(t, 3), 2);                  /* el mas cercano */
    t[2].held = true;
    CHECK_EQ(ledTargetIndex(t, 3), 0);                  /* presente gana a retenido */
    t[0].visible = false;
    CHECK_EQ(ledTargetIndex(t, 3), 2);                  /* solo queda el retenido */
}

/* ── calibracion tactil ─────────────────────────────────────────────── */

static void test_touch_affine() {
    std::puts("calibracion tactil afin (5 puntos)");
    /* Panel "real": ejes intercambiados, Y invertido, escala ~0.09 px/LSB. */
    Affine truth{0.0f, 0.0912f, -27.4f, -0.0683f, 0.0f, 259.6f};
    const ScreenPoint scr[5] = {{30, 30}, {290, 30}, {290, 210}, {30, 210}, {160, 120}};
    RawPoint raw[5];
    /* invertir a mano: sx = b*ry + c -> ry = (sx - c)/b ; sy = d*rx + f -> rx = (sy - f)/d */
    for (int i = 0; i < 5; i++) {
        raw[i].x = (int16_t)std::lround((scr[i].y - truth.f) / truth.d);
        raw[i].y = (int16_t)std::lround((scr[i].x - truth.c) / truth.b);
    }
    raw[4].x += 6; raw[4].y -= 5;          /* algo de ruido en el centro */
    Affine a;
    CHECK(solveAffine(raw, scr, 5, a));
    CHECK(plausibleAffine(a));
    float sx, sy;
    applyAffine(a, raw[1].x, raw[1].y, sx, sy);
    CHECK(std::fabs(sx - 290) < 3 && std::fabs(sy - 30) < 3);
    CHECK(maxResidualPx(a, raw, scr, 5) < 3.0f);

    /* puntos alineados -> sistema singular -> rechazado */
    const RawPoint line[3] = {{100, 100}, {200, 200}, {300, 300}};
    const ScreenPoint sl[3] = {{10, 10}, {20, 20}, {30, 30}};
    CHECK(!solveAffine(line, sl, 3, a));

    /* matriz absurda (casi cero) -> no plausible */
    Affine tiny{0.00001f, 0, 0, 0, 0.00001f, 0};
    CHECK(!plausibleAffine(tiny));
}

int main() {
    test_decode_sign();
    test_single_frame();
    test_byte_by_byte_and_garbage();
    test_truncated_frame_recovers_next();
    test_bad_tail_rejected();
    test_ack_frames();
    test_ack_absurd_length();
    test_large_burst();
    test_build_command();
    test_tracker_smoothing_and_hold();
    test_tracker_no_hold_and_mirror();
    test_tracker_trail_bounded();
    test_settings_sanitize();
    test_geometry();
    test_touch_affine();
    test_motion_and_led_target();
    std::printf("\n%d OK / %d fallos\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
