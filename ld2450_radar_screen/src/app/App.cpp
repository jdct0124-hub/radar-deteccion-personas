#include "App.h"

#include <Arduino.h>
#include <stdio.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/FrameCanvas.h"
#include "../display/Theme.h"
#include "../display/Touch.h"
#include "../net/NetTask.h"
#include "../radar/RadarModel.h"
#include "../radar/RadarTask.h"
#include "../storage/Settings.h"
#include "../system/StatusLed.h"
#include "../system/SystemState.h"
#include "../ui/Ui.h"

namespace app {

namespace {

constexpr uint32_t kWifiBootWaitMs = 3000;
constexpr uint32_t kReadyShowMs    = 700;
int16_t s_bootY = 40;

/* Una linea del log de arranque, en la TFT y por serie. */
void bootLine(const char* what, const char* result, uint16_t color) {
    display::text(12, s_bootY, what, theme::TEXT, theme::BG, 1);
    display::text(190, s_bootY, result, color, theme::BG, 1, SCREEN_W - 196);
    Serial.printf("[boot] %-20s %s\n", what, result);
    s_bootY += 14;
}

/* Todos los CS en alto ANTES del primer trafico SPI: un periferico con el CS
 * flotando contestaria a la vez que la TFT y corromperia MISO. */
void deselectSpiDevices() {
    for (int8_t pin : {PIN_TFT_CS, PIN_TOUCH_CS, PIN_SD_CS}) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
    }
}

void bootDisplay() {
    const bool ok = display::begin();
    sys().display = ok ? CompState::OK : CompState::WARN;
    sys().displayMode = display::modeRegister();
    char title[32];
    snprintf(title, sizeof title, "%s v%s", FW_NAME, FW_VERSION);
    display::text(12, 12, title, theme::ACCENT, theme::BG, 2);
    char v[24];
    snprintf(v, sizeof v, ok ? "OK (0x%02X)" : "SIN LECTURA (0x%02X)", sys().displayMode);
    bootLine("Pantalla ILI9341", v, ok ? theme::ACCENT : theme::WARN);
}

void bootMemory() {
    char v[24];
    const bool psram = psramFound();
    sys().psram = psram ? CompState::OK : CompState::FAIL;
    if (psram) snprintf(v, sizeof v, "%u KB", (unsigned)(ESP.getPsramSize() / 1024));
    bootLine("PSRAM", psram ? v : "NO (elige OPI PSRAM)", psram ? theme::ACCENT : theme::ERROR);

    FrameCanvas& c = frameCanvas();
    const bool ok = c.allocate();
    sys().canvas = ok ? (c.inPsram() ? CompState::OK : CompState::WARN) : CompState::FAIL;
    sys().canvasInPsram = c.inPsram();
    bootLine("Framebuffer", !ok ? "ERROR: radar sin video" : (c.hasBackground() ? "2x150 KB PSRAM" : "150 KB RAM interna"),
             !ok ? theme::ERROR : theme::ACCENT);
}

void bootTouch() {
    const bool ok = touch::begin();
    sys().touch = ok ? CompState::OK : CompState::OFF;
    bootLine("Tactil XPT2046", ok ? "OK" : "NO DETECTADO (usa serie)", ok ? theme::ACCENT : theme::WARN);
}

void bootSettings() {
    const settings::LoadResult r = settings::begin();
    const bool ok = r == settings::LoadResult::OK || r == settings::LoadResult::FIRST_BOOT;
    sys().storage = ok ? CompState::OK : CompState::WARN;
    bootLine("Ajustes", settings::loadResultName(r), ok ? theme::ACCENT : theme::WARN);
}

void bootRadar() {
    const bool started = radarTask::begin();
    sys().radarUart = started ? CompState::OK : CompState::FAIL;
    if (!started) { bootLine("Radar LD2450", "ERROR UART", theme::ERROR); return; }
    const uint32_t t0 = millis();
    RadarSnapshot s;
    do {
        delay(20);
        radarModel::snapshot(s);
    } while (s.link != RadarLink::OK && millis() - t0 < RADAR_BOOT_WAIT_MS);
    radarTask::post(RadarCommand::QUERY_INFO);   /* firmware y modo, en segundo plano */
    if (s.link == RadarLink::OK) bootLine("Radar LD2450", "OK", theme::ACCENT);
    else bootLine("Radar LD2450", "RADAR SIN DATOS (RX GPIO17?)", theme::ERROR);
}

void bootWifi() {
    const bool want = settings::get().wifiEnabled;
    if (!netTask::begin()) { bootLine("WiFi AP", "ERROR (tarea)", theme::ERROR); return; }
    if (!want) { bootLine("WiFi AP", "OFF (ajustes)", theme::MUTED); return; }
    const uint32_t t0 = millis();
    WifiState w;
    while ((w = sys().wifi.load()) != WifiState::AP_READY && w != WifiState::FAIL &&
           millis() - t0 < kWifiBootWaitMs) {
        delay(20);
    }
    if (w == WifiState::AP_READY) bootLine("WiFi AP", AP_SSID, theme::ACCENT);
    else bootLine("WiFi AP", w == WifiState::FAIL ? "WIFI ERROR" : "WIFI OFFLINE", theme::ERROR);
}

}  // namespace

void setup() {
    Serial.begin(115200);
    deselectSpiDevices();
    statusLed::begin();
    bootDisplay();
    bootMemory();
    bootTouch();
    bootSettings();
    bootRadar();
    bootWifi();
    s_bootY += 6;
    bootLine("SISTEMA", "READY", theme::ACCENT);
    Serial.println(F("Navegacion por serie: ? para ayuda"));
    delay(kReadyShowMs);
    ui::begin();
}

void loop() {
    ui::loop();
}

}  // namespace app
