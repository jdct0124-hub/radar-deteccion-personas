#include "Ui.h"

#include <Arduino.h>
#include <esp_heap_caps.h>
#include <math.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/Theme.h"
#include "../display/Touch.h"
#include "../radar/RadarModel.h"
#include "../radar/RadarTask.h"
#include "../storage/Settings.h"
#include "../system/StatusLed.h"
#include "../system/SystemState.h"
#include "Screens.h"

namespace ui {

namespace {

HomeScreen   s_home;
RadarScreen  s_radar(false);
RadarScreen  s_full(true);
ConfigScreen s_config;
DiagScreen   s_diag;
CalibScreen  s_calib;

Screen* const s_screens[] = {&s_home, &s_radar, &s_full, &s_config, &s_diag, &s_calib};
static_assert(sizeof(s_screens) / sizeof(s_screens[0]) == (size_t)ScreenId::COUNT,
              "una pantalla por ScreenId");

ScreenId s_current  = ScreenId::HOME;
ScreenId s_pending  = ScreenId::HOME;
bool     s_switch   = false;
uint32_t s_statusMs = 0;

Screen& current() { return *s_screens[(size_t)s_current]; }

void enterCurrent() {
    Screen& sc = current();
    if (sc.hasStatusBar()) {
        display::tft().fillRect(0, kStatusBarH, SCREEN_W, SCREEN_H - kStatusBarH, theme::BG);
        statusBar::draw(sc.title(), s_current != ScreenId::HOME);
    } else {
        display::tft().fillScreen(theme::BG);
    }
    sc.enter();
}

/* Estado del radar y del sistema por serie (lo mismo que DIAGNOSTICO). */
void printStatus() {
    RadarSnapshot s;
    radarModel::snapshot(s);
    SystemState& st = sys();
    const SettingsData cfg = settings::get();
    Serial.printf("ajustes: alcance=%u mm suavizado=%s retencion=%u ms estelas=%d etiquetas=%d "
                  "espejo=%d wifi=%d%s\n", cfg.rangeMm, smoothingName(cfg.smoothing), cfg.holdMs,
                  cfg.trails, cfg.labels, cfg.mirrorX, cfg.wifiEnabled,
                  settings::dirty() ? " (sin guardar)" : "");
    Serial.printf("%sradar=%s fps=%u.%u bytes=%lu ok=%lu mal=%lu desc=%lu ack=%lu uartErr=%lu "
                  "reaperturas=%lu fw=%s modo=%d presentes=%u\n",
                  s.info.simulated ? "[SIMULACION] " : "", radarModel::linkName(s.link), s.stats.fpsX10 / 10, s.stats.fpsX10 % 10,
                  (unsigned long)s.stats.bytesIn, (unsigned long)s.stats.dataFrames,
                  (unsigned long)s.stats.badFrames, (unsigned long)s.stats.discardedBytes,
                  (unsigned long)s.stats.ackFrames, (unsigned long)s.stats.uartErrors,
                  (unsigned long)s.stats.uartReopens, s.info.firmware[0] ? s.info.firmware : "?",
                  s.info.trackingMode, (unsigned)s.present);
    for (uint8_t i = 0; i < ld2450::kMaxTargets; i++) {
        const Track& t = s.tracks[i];
        if (t.visible)
            Serial.printf("  T%u x=%d y=%d dist=%.2fm v=%d res=%u %s\n", i + 1, t.rawX, t.rawY,
                          sqrtf((float)t.rawX * t.rawX + (float)t.rawY * t.rawY) / 1000.0f, t.speed,
                          t.resolution, t.held ? "(retenido)" : "");
    }
    Serial.printf("heap=%u min=%u psram=%u uiFps=%u.%u render ult/med/max=%lu/%lu/%lu us pila r/n/ui=%u/%u/%u "
                  "wifi=%s cli=%u http=%lu\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
                  st.uiFpsX10.load() / 10, st.uiFpsX10.load() % 10,
                  (unsigned long)st.renderLastUs.load(), (unsigned long)st.renderAvgUs.load(),
                  (unsigned long)st.renderMaxUs.load(),
                  st.radarTask ? (unsigned)uxTaskGetStackHighWaterMark(st.radarTask) : 0,
                  st.netTask ? (unsigned)uxTaskGetStackHighWaterMark(st.netTask) : 0,
                  st.uiTask ? (unsigned)uxTaskGetStackHighWaterMark(st.uiTask) : 0,
                  wifiStateName(st.wifi.load()), (unsigned)st.apClients.load(),
                  (unsigned long)st.httpRequests.load());
}

/* Respaldo sin tactil: navegacion por el monitor serie (115200). */
void serialCommands() {
    while (Serial.available()) {
        switch (Serial.read()) {
            case 'h': go(ScreenId::HOME); break;
            case 'r': go(ScreenId::RADAR); break;
            case 'f': go(ScreenId::FULLSCREEN); break;
            case 'c': go(ScreenId::CONFIG); break;
            case 'd': go(ScreenId::DIAG); break;
            case 'b': go(current().parent()); break;
            case 's': printStatus(); break;
            case 'p': radarTask::post(RadarCommand::PROBE_PINS); break;
            case 'q': radarTask::post(RadarCommand::QUERY_INFO); break;
            case 'k': go(ScreenId::CALIB); break;
            case 'x':
                radarTask::setSimulation(!radarTask::simulation());
                Serial.printf("Simulacion %s\n", radarTask::simulation() ? "ON" : "OFF");
                break;
            case '?':
                Serial.println(F("Comandos: h=home r=radar f=completa c=ajustes d=diag b=atras s=estado x=simulacion p=sonda pines q=consultar radar k=calibrar tactil"));
                break;
            default: break;
        }
    }
}

}  // namespace

void go(ScreenId id) {
    if (id >= ScreenId::COUNT) return;
    s_pending = id;
    s_switch  = true;     /* se aplica en loop(): nunca a mitad de un dibujo */
}

void begin() {
    sys().uiTask = xTaskGetCurrentTaskHandle();
    s_current = ScreenId::HOME;
    enterCurrent();
}

void loop() {
    serialCommands();

    touch::Event e;
    if (touch::poll(e)) {
        if (e.down) {
            current().onPress(e.x, e.y);
        } else if (e.tap) {
            if (current().hasStatusBar() && statusBar::backHit(e.x, e.y) &&
                s_current != ScreenId::HOME) {
                go(current().parent());
            } else {
                current().onTap(e.x, e.y);
            }
        }
    }

    if (s_switch) {
        s_switch  = false;
        current().leave();
        s_current = s_pending;
        enterCurrent();
    }

    uint32_t now = millis();
    current().update(now);
    statusLed::update(now);
    if (current().hasStatusBar() && now - s_statusMs >= UI_STATUS_PERIOD_MS) {
        s_statusMs = now;
        statusBar::refresh();
    }
    vTaskDelay(pdMS_TO_TICKS(2));   /* cede CPU: el core 1 tambien es del radar */
}

}  // namespace ui
