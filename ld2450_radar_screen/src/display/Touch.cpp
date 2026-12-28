#include "Touch.h"

#include <Arduino.h>
#include <Preferences.h>
#include <SPI.h>

#include "../config/Config.h"

namespace touch {

namespace {

constexpr uint8_t CMD_X  = 0xD0;
constexpr uint8_t CMD_Y  = 0x90;
constexpr uint8_t CMD_Z1 = 0xB0;
constexpr uint8_t CMD_Z2 = 0xC0;
constexpr int     kSamples   = 5;
constexpr int     kMinZ      = 300;    /* presion minima de contacto */
constexpr uint32_t kPollMs   = 20;
constexpr char     kNvsKey[] = "touchA";   /* formato afin; "touch" era el viejo */

/* Por defecto (sin calibrar): recorrido 300..3800 en ambos ejes, X de
 * pantalla desde el canal Y del ADC y ambos invertidos. Es la orientacion
 * MEDIDA en este modulo; la de la calculadora tenia el eje X espejado. */
constexpr float kSx = (SCREEN_W - 1) / 3500.0f, kSy = (SCREEN_H - 1) / 3500.0f;
constexpr Affine kDefault = {0.0f, -kSx, 3800.0f * kSx,
                             -kSy, 0.0f, 3800.0f * kSy};

bool   s_ok  = false;
Affine s_cal = kDefault;

uint16_t xfer(uint8_t cmd) {
    SPI.beginTransaction(SPISettings(TOUCH_SPI_HZ, MSBFIRST, SPI_MODE0));
    digitalWrite(PIN_TOUCH_CS, LOW);
    SPI.transfer(cmd);
    uint8_t hi = SPI.transfer(0x00);
    uint8_t lo = SPI.transfer(0x00);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    SPI.endTransaction();
    return (uint16_t)(((hi << 8) | lo) >> 3);
}

uint16_t medianOf(uint8_t cmd) {
    uint16_t v[kSamples];
    for (int i = 0; i < kSamples; i++) v[i] = xfer(cmd);
    for (int i = 1; i < kSamples; i++) {
        uint16_t k = v[i];
        int j = i - 1;
        while (j >= 0 && v[j] > k) { v[j + 1] = v[j]; j--; }
        v[j + 1] = k;
    }
    return v[kSamples / 2];
}

int pressure() {
    return (int)xfer(CMD_Z1) + 4095 - (int)xfer(CMD_Z2);
}

void loadCal() {
    Preferences p;
    s_cal = kDefault;
    if (!p.begin(NVS_NAMESPACE, true)) return;
    Affine m;
    if (p.isKey(kNvsKey) && p.getBytes(kNvsKey, &m, sizeof m) == sizeof m && plausibleAffine(m))
        s_cal = m;
    p.end();
}

int16_t clampPx(float v, int16_t size) {
    long r = lroundf(v);
    return (int16_t)(r < 0 ? 0 : (r > size - 1 ? size - 1 : r));
}

void mapToScreen(int16_t rx, int16_t ry, int16_t& sx, int16_t& sy) {
    float fx, fy;
    applyAffine(s_cal, rx, ry, fx, fy);
    sx = clampPx(fx, SCREEN_W);
    sy = clampPx(fy, SCREEN_H);
}

}  // namespace

bool begin() {
    pinMode(PIN_TOUCH_CS, OUTPUT);
    digitalWrite(PIN_TOUCH_CS, HIGH);
    delay(2);
    uint16_t lo = 0xFFFF, hi = 0;
    for (int i = 0; i < 8; i++) {
        uint16_t v = (uint16_t)((xfer(CMD_X) + xfer(CMD_Y)) / 2);
        if (v < lo) lo = v;
        if (v > hi) hi = v;
        delay(1);
    }
    bool saturated = (lo == 0 && hi == 0) || lo >= 4090;
    bool stable    = (hi - lo) < 400;
    s_ok = !saturated && stable;
    if (s_ok) loadCal();
    return s_ok;
}

bool available() { return s_ok; }

bool readRaw(int16_t& rx, int16_t& ry, int16_t* z) {
    if (!s_ok) return false;
    const int p = pressure();
    if (z) *z = (int16_t)p;
    if (p < kMinZ) return false;
    rx = (int16_t)medianOf(CMD_X);
    ry = (int16_t)medianOf(CMD_Y);
    /* el dedo pudo levantarse durante la lectura: confirmar contacto */
    return pressure() >= kMinZ;
}

bool poll(Event& e) {
    e.tap = false;
    if (!s_ok) return false;
    static uint32_t last = 0;
    uint32_t now = millis();
    if (now - last < kPollMs) return false;
    last = now;

    static bool    wasDown = false;
    static int16_t lastX = 0, lastY = 0;
    int16_t rx, ry;
    if (readRaw(rx, ry)) {
        mapToScreen(rx, ry, lastX, lastY);
        e.x = lastX; e.y = lastY; e.down = true;
        wasDown = true;
        return true;
    }
    if (wasDown) {
        wasDown = false;
        e.x = lastX; e.y = lastY; e.down = false; e.tap = true;
        return true;
    }
    return false;
}

Affine calibration() { return s_cal; }

Affine defaultCalibration() { return kDefault; }

bool applyCalibration(const Affine& m) {
    if (!plausibleAffine(m)) return false;
    s_cal = m;
    return true;
}

bool saveCalibration() {
    Preferences p;
    if (!p.begin(NVS_NAMESPACE, false)) return false;
    bool ok = p.putBytes(kNvsKey, &s_cal, sizeof s_cal) == sizeof s_cal;
    p.remove("touch");                        /* formato antiguo, ya no se usa */
    p.end();
    return ok;
}

}  // namespace touch
