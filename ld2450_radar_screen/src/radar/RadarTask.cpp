#include "RadarTask.h"

#include <Arduino.h>
#include <HardwareSerial.h>
#include <driver/gpio.h>
#include <esp_cpu.h>

#include <math.h>

#include <atomic>

#include "../config/Config.h"
#include "../storage/Settings.h"
#include "../system/SystemState.h"
#include "Ld2450Protocol.h"
#include "RadarModel.h"

namespace radarTask {

namespace {

HardwareSerial        s_uart(RADAR_UART_NUM);
ld2450::Parser        s_parser;
QueueHandle_t         s_queue = nullptr;
TrackerConfig         s_cfg   = {};
uint32_t              s_cfgRevision = 0;
std::atomic<uint32_t> s_uartErrors{0};
std::atomic<bool>     s_simulate{false};
uint32_t              s_reopens = 0;

/* Ultimo ACK recibido. Solo lo tocan el parser y waitAck(), ambos en esta
 * tarea, asi que no necesita proteccion. */
ld2450::AckFrame s_lastAck = {};
bool             s_ackPending = false;

struct ModelSink : ld2450::ParserSink {
    void onDataFrame(const ld2450::DataFrame& f) override {
        if (!s_simulate.load()) radarModel::ingest(f, millis(), s_cfg);
    }
    void onAckFrame(const ld2450::AckFrame& a) override {
        s_lastAck = a;
        s_ackPending = true;
    }
} s_sink;

bool openUart() {
    s_uart.setRxBufferSize(RADAR_RX_BUF);       /* antes de begin() */
    s_uart.begin(RADAR_BAUD, SERIAL_8N1, PIN_RADAR_RX, PIN_RADAR_TX);
    s_uart.onReceiveError([](hardwareSerial_error_t) { s_uartErrors++; });
    return (bool)s_uart;
}

/* Vacia lo que haya en la UART hacia el parser. Devuelve bytes leidos. */
size_t pump() {
    uint8_t buf[64];
    size_t total = 0;
    int avail;
    while ((avail = s_uart.available()) > 0) {
        size_t n = s_uart.read(buf, (size_t)avail < sizeof buf ? (size_t)avail : sizeof buf);
        if (n == 0) break;
        s_parser.feed(buf, n, s_sink);
        total += n;
    }
    return total;
}

void refreshConfig() {
    uint32_t rev = settings::revision();
    if (rev == s_cfgRevision) return;
    SettingsData st = settings::get();
    bool mirrorChanged = st.mirrorX != s_cfg.mirrorX;
    s_cfg = TrackerConfig{st.smoothing, st.holdMs, st.mirrorX};
    s_cfgRevision = rev;
    if (mirrorChanged) radarModel::clearTracks();   /* estelas en el lado viejo */
}

/* ── comandos ─────────────────────────────────────────────────────────── */

bool sendAndWait(uint8_t command, const uint8_t* value, size_t len, ld2450::AckFrame* out) {
    uint8_t frame[32];
    size_t n = ld2450::buildCommand(command, value, len, frame, sizeof frame);
    if (n == 0) return false;
    s_ackPending = false;
    s_uart.write(frame, n);
    uint32_t t0 = millis();
    while (millis() - t0 < RADAR_ACK_TIMEOUT_MS) {
        pump();
        if (s_ackPending && s_lastAck.command == command) {
            if (out) *out = s_lastAck;
            return s_lastAck.ok;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return false;
}

/* enable-config -> comando -> disable-config. El disable se manda SIEMPRE:
 * si el radar se quedara en modo configuracion dejaria de enviar tramas. */
bool configCommand(uint8_t command, const uint8_t* value, size_t len,
                   ld2450::AckFrame* out, bool endConfig = true) {
    static const uint8_t kEnable[2] = {0x01, 0x00};
    bool ok = sendAndWait(ld2450::cmd::ENABLE_CONFIG, kEnable, 2, nullptr) &&
              sendAndWait(command, value, len, out);
    if (endConfig) sendAndWait(ld2450::cmd::DISABLE_CONFIG, nullptr, 0, nullptr);
    return ok;
}

bool queryInfo() {
    ld2450::AckFrame a;
    bool okFw = configCommand(ld2450::cmd::READ_FIRMWARE, nullptr, 0, &a);
    char fw[20];
    if (okFw && ld2450::formatFirmwareVersion(a, fw, sizeof fw)) radarModel::setFirmware(fw);
    bool okMode = configCommand(ld2450::cmd::QUERY_MODE, nullptr, 0, &a);
    if (okMode) radarModel::setTrackingMode((int8_t)ld2450::trackingModeFromAck(a));
    return okFw || okMode;
}

/* ── diagnostico de cableado ──────────────────────────────────────────── */

/* Mide un pin como entrada digital (con pull-down, para que un cable suelto
 * lea 0 y no ruido): % de tiempo en alto, flancos y el pulso mas corto.
 * Con el TX del LD2450 bien conectado se espera reposo en alto (~100 %),
 * cientos de flancos (rafagas de 30 B a ~20 Hz) y pulso minimo ~3,9 us
 * (1 bit a 256000). Bloquea 300 ms; solo se usa a peticion. */
void probePin(int8_t pin) {
    pinMode(pin, INPUT_PULLDOWN);
    delayMicroseconds(50);
    const uint32_t kWindowUs = 300000;
    uint32_t edges = 0, highs = 0, samples = 0, minCycles = UINT32_MAX;
    int last = gpio_get_level((gpio_num_t)pin);
    uint32_t lastEdge = esp_cpu_get_cycle_count();
    const uint32_t t0 = micros();
    while (micros() - t0 < kWindowUs) {
        int v = gpio_get_level((gpio_num_t)pin);
        samples++;
        highs += (uint32_t)v;
        if (v != last) {
            uint32_t now = esp_cpu_get_cycle_count();
            if (edges > 0 && now - lastEdge < minCycles) minCycles = now - lastEdge;
            lastEdge = now;
            last = v;
            edges++;
        }
    }
    const uint32_t mhz = getCpuFrequencyMhz();
    const float minUs = minCycles == UINT32_MAX ? 0.0f : (float)minCycles / mhz;
    Serial.printf("  GPIO%d: alto %lu%%  flancos %lu  pulso min %.2f us  (~%lu baud)\n", pin,
                  (unsigned long)(samples ? highs * 100 / samples : 0), (unsigned long)edges, minUs,
                  (unsigned long)(minUs > 0 ? 1e6f / minUs : 0));
}

void probePins() {
    Serial.println(F("Sonda de pines del radar (UART suelta unos 3 s):"));
    s_uart.end();
    probePin(PIN_RADAR_RX);
    probePin(PIN_RADAR_TX);
    /* Barrido del resto de GPIO libres para encontrar un cable mal puesto.
     * Se excluyen el bus SPI/TFT (9-15), USB (19/20), consola, flash y PSRAM. */
    static const int8_t kScan[] = {1, 2, 3, 4, 5, 6, 7, 8, 16, 21, 38, 39, 40, 41, 42, 47, 48};
    Serial.println(F("  Barrido de otros GPIO (solo se listan los que tienen actividad):"));
    for (int8_t pin : kScan) {
        pinMode(pin, INPUT_PULLDOWN);
        delayMicroseconds(50);
        uint32_t edges = 0, highs = 0, samples = 0;
        int last = gpio_get_level((gpio_num_t)pin);
        const uint32_t t0 = micros();
        while (micros() - t0 < 150000) {
            int v = gpio_get_level((gpio_num_t)pin);
            samples++;
            highs += (uint32_t)v;
            if (v != last) { edges++; last = v; }
        }
        uint32_t pct = samples ? highs * 100 / samples : 0;
        if (edges > 10 || pct > 50)
            Serial.printf("    GPIO%d: alto %lu%%  flancos %lu%s\n", pin, (unsigned long)pct,
                          (unsigned long)edges, edges > 50 ? "  <-- parece una UART" : "");
        pinMode(pin, INPUT);
    }
    pinMode(PIN_SD_CS, OUTPUT);           /* devolver el CS de la SD a reposo */
    digitalWrite(PIN_SD_CS, HIGH);
    openUart();
    Serial.println(F("  Esperado en RX: alto ~100%, cientos de flancos, ~256000 baud."));
}

bool execute(RadarCommand c) {
    static const uint8_t kOn[2] = {0x01, 0x00}, kOff[2] = {0x00, 0x00};
    switch (c) {
        case RadarCommand::QUERY_INFO:
            return queryInfo();
        case RadarCommand::SET_SINGLE:
        case RadarCommand::SET_MULTI: {
            bool multi = c == RadarCommand::SET_MULTI;
            bool ok = configCommand(multi ? ld2450::cmd::MULTI_TARGET : ld2450::cmd::SINGLE_TARGET,
                                    nullptr, 0, nullptr);
            if (ok) radarModel::setTrackingMode(multi ? 2 : 1);
            return ok;
        }
        case RadarCommand::BLUETOOTH_ON:
        case RadarCommand::BLUETOOTH_OFF: {
            bool ok = configCommand(ld2450::cmd::BLUETOOTH,
                                    c == RadarCommand::BLUETOOTH_ON ? kOn : kOff, 2, nullptr);
            return ok && configCommand(ld2450::cmd::RESTART, nullptr, 0, nullptr, false);
        }
        case RadarCommand::RESTART:
            return configCommand(ld2450::cmd::RESTART, nullptr, 0, nullptr, false);
        case RadarCommand::PROBE_PINS:
            probePins();
            return true;
    }
    return false;
}

/* ── simulacion ───────────────────────────────────────────────────────── */

/* Tres trayectorias que ejercitan lo que importa visualmente: cruce lateral,
 * aproximacion frontal y giro (estela curva). La velocidad es la radial,
 * como la del LD2450 (cm/s, < 0 = se acerca). */
void simulateFrame(uint32_t now) {
    static uint32_t last = 0;
    static float prevDist[ld2450::kMaxTargets] = {};
    if (now - last < 50) return;          /* ~20 Hz, como el LD2450 real */
    const float dt = last ? (now - last) / 1000.0f : 0.05f;
    last = now;
    const float t = now / 1000.0f;
    const float xs[3] = {1800.0f * sinf(t * 0.45f), -900.0f, 1200.0f + 700.0f * cosf(t * 0.8f)};
    const float ys[3] = {2500.0f, 5600.0f - fmodf(t * 600.0f, 5000.0f), 3800.0f + 700.0f * sinf(t * 0.8f)};
    ld2450::DataFrame f = {};
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        float d = sqrtf(xs[i] * xs[i] + ys[i] * ys[i]);
        float v = prevDist[i] > 0 ? (d - prevDist[i]) / 10.0f / dt : 0.0f;   /* mm -> cm/s */
        prevDist[i] = d;
        f.targets[i] = ld2450::RawTarget{(int16_t)xs[i], (int16_t)ys[i], (int16_t)lroundf(v), 320, true};
    }
    radarModel::ingest(f, now, s_cfg);
}

/* ── estadisticas y recuperacion ─────────────────────────────────────── */

void publishStats(uint32_t now) {
    static uint32_t lastMs = 0, lastFrames = 0;
    if (now - lastMs < 1000) return;
    const ld2450::ParserStats& p = s_parser.stats();
    RadarStats st = {};
    st.bytesIn        = p.bytesIn;
    st.dataFrames     = p.dataFrames;
    st.ackFrames      = p.ackFrames;
    st.badFrames      = p.badFrames;
    st.discardedBytes = p.discardedBytes;
    st.uartErrors     = s_uartErrors.load();
    st.uartReopens    = s_reopens;
    st.fpsX10 = (uint16_t)((p.dataFrames - lastFrames) * 10000UL / (now - lastMs));
    radarModel::setStats(st);
    lastFrames = p.dataFrames;
    lastMs = now;
}

/* Silencio prolongado: el radar pudo quedarse en modo configuracion (un
 * comando interrumpido) o la UART en mal estado. Se intenta salir del modo
 * configuracion y se reabre la UART; nunca se bloquea esperando. */
void recoverIfSilent(uint32_t now) {
    static uint32_t lastAttempt = 0;
    RadarSnapshot s;
    radarModel::snapshot(s);
    /* Sin ninguna trama todavia, el silencio se cuenta desde el arranque. */
    uint32_t since = s.link == RadarLink::WAITING ? now : now - s.stats.lastFrameMs;
    if (s_simulate.load()) return;
    if (since < RADAR_RECOVER_MS || now - lastAttempt < RADAR_RECOVER_MS) return;
    lastAttempt = now;
    s_reopens++;
    sendAndWait(ld2450::cmd::DISABLE_CONFIG, nullptr, 0, nullptr);
    s_uart.end();
    openUart();
}

void taskBody(void*) {
    for (;;) {
        refreshConfig();
        RadarCommand c;
        if (xQueueReceive(s_queue, &c, 0) == pdTRUE) {
            radarModel::setCmdState(RadarCmdState::BUSY);
            bool ok = execute(c);
            radarModel::setCmdState(ok ? RadarCmdState::OK : RadarCmdState::NO_REPLY);
        }
        size_t got = pump();
        uint32_t now = millis();
        if (s_simulate.load()) simulateFrame(now);
        radarModel::tick(now, s_cfg);
        publishStats(now);
        recoverIfSilent(now);
        if (got == 0) vTaskDelay(pdMS_TO_TICKS(4));
    }
}

}  // namespace

bool begin() {
    radarModel::begin();
    refreshConfig();
    s_queue = xQueueCreate(4, sizeof(RadarCommand));
    bool uartOk = openUart();
    if (s_queue == nullptr) return false;
    BaseType_t r = xTaskCreatePinnedToCore(taskBody, "radar", RADAR_TASK_STACK, nullptr,
                                           RADAR_TASK_PRIO, &sys().radarTask, RADAR_TASK_CORE);
    return uartOk && r == pdPASS;
}

void setSimulation(bool on) {
    s_simulate.store(on);
    radarModel::clearTracks();
    radarModel::setSimulated(on);
}

bool simulation() { return s_simulate.load(); }

bool post(RadarCommand c) {
    return s_queue != nullptr && xQueueSend(s_queue, &c, 0) == pdTRUE;
}

}  // namespace radarTask
