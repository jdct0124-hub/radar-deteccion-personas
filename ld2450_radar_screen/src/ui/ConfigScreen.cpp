#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/Theme.h"
#include "../radar/RadarModel.h"
#include "../radar/RadarTask.h"
#include "../storage/Settings.h"
#include "Screens.h"

/*
 * AJUSTES, en dos pestanas para no meter todo en 320x240:
 *
 *   BASICA:   alcance, suavizado, retencion, estelas, etiquetas
 *   AVANZADA: espejo X, WiFi, modo del radar, Bluetooth del radar, y
 *             acciones (reiniciar radar, calibrar tactil, valores por defecto)
 *
 * Los cambios de ajustes se aplican al momento (en RAM) y se ven tambien en
 * la web; GUARDAR los escribe en NVS. Modo y Bluetooth no son ajustes del
 * ESP: son comandos que el LD2450 guarda en su propia memoria.
 */

namespace {

constexpr int16_t kTabY = kStatusBarH + 3;
constexpr int16_t kRow0 = 54;
constexpr int16_t kRowH = 28;   /* 5 filas: 54..194, mensaje en 196 */
constexpr int16_t kMinusX = 196, kValX = 232, kPlusX = 284, kBtnW = 32, kBtnH = 24;

const Button kTabBasic = {4,   kTabY, 154, 24, "BASICA"};
const Button kTabAdv   = {162, kTabY, 154, 24, "AVANZADA"};
const Button kSave     = {4,   206, 154, 30, "GUARDAR"};
const Button kRevert   = {162, 206, 154, 30, "DESCARTAR"};

/* pestana avanzada: botones especiales */
const Button kBtOff     = {196, kRow0 + 3 * kRowH + 2, 58, kBtnH, "OFF"};
const Button kBtOn      = {258, kRow0 + 3 * kRowH + 2, 58, kBtnH, "ON"};
const Button kRestart   = {4,   kRow0 + 4 * kRowH + 2, 102, 26, "REINICIAR"};
const Button kCalib     = {110, kRow0 + 4 * kRowH + 2, 100, 26, "CALIBRAR"};
const Button kDefaults  = {214, kRow0 + 4 * kRowH + 2, 102, 26, "DEFECTO"};

const char* const kBasicLabels[] = {"Alcance", "Suavizado", "Retencion", "Estelas", "Etiquetas"};
const char* const kAdvLabels[]   = {"Espejo X", "WiFi AP", "Modo radar", "Bluetooth"};
constexpr uint8_t kBasicRows = 5, kAdvRows = 4;

Button minusAt(uint8_t row) { return Button{kMinusX, (int16_t)(kRow0 + row * kRowH + 2), kBtnW, kBtnH, "-"}; }
Button plusAt(uint8_t row)  { return Button{kPlusX,  (int16_t)(kRow0 + row * kRowH + 2), kBtnW, kBtnH, "+"}; }
Button toggleAt(uint8_t row) { return Button{kMinusX, (int16_t)(kRow0 + row * kRowH + 2), 120, kBtnH, ""}; }

bool isToggleRow(bool adv, uint8_t row) {
    return adv ? row <= 2 : row >= 3;
}

const char* onOff(bool b) { return b ? "ON" : "OFF"; }

}  // namespace

void ConfigScreen::enter() {
    memset(values_, 0, sizeof values_);
    footer_[0] = '\0';
    lastRev_ = settings::revision();
    lastRadarSeq_ = radarModel::seq();
    drawTabs();
    drawRows(true);
    drawFooter(true);
}

void ConfigScreen::drawTabs() {
    drawButton(kTabBasic, !advanced_);
    drawButton(kTabAdv, advanced_);
}

void ConfigScreen::drawRows(bool force) {
    Adafruit_ILI9341& t = display::tft();
    const SettingsData s = settings::get();
    RadarSnapshot rs;
    radarModel::snapshot(rs);
    if (force) t.fillRect(0, kRow0 - 2, SCREEN_W, 206 - kRow0, theme::BG);

    const uint8_t rows = advanced_ ? kAdvRows : kBasicRows;
    for (uint8_t r = 0; r < rows; r++) {
        char v[14];
        if (!advanced_) {
            switch (r) {
                case 0: snprintf(v, sizeof v, "%u m", s.rangeMm / 1000); break;
                case 1: snprintf(v, sizeof v, "%s", smoothingName(s.smoothing)); break;
                case 2: snprintf(v, sizeof v, "%u ms", s.holdMs); break;
                case 3: snprintf(v, sizeof v, "%s", onOff(s.trails)); break;
                default: snprintf(v, sizeof v, "%s", onOff(s.labels)); break;
            }
        } else {
            switch (r) {
                case 0: snprintf(v, sizeof v, "%s", onOff(s.mirrorX)); break;
                case 1: snprintf(v, sizeof v, "%s", onOff(s.wifiEnabled)); break;
                case 2: snprintf(v, sizeof v, "%s", rs.info.trackingMode == 2 ? "MULTI"
                                                  : rs.info.trackingMode == 1 ? "UNO" : "?"); break;
                default: v[0] = '\0'; break;
            }
        }
        if (!force && strcmp(v, values_[r]) == 0) continue;
        strncpy(values_[r], v, sizeof values_[r] - 1);
        const int16_t y = kRow0 + r * kRowH;
        if (force) display::text(6, y + 6, (advanced_ ? kAdvLabels : kBasicLabels)[r],
                                 theme::TEXT, theme::BG, 2);
        if (advanced_ && r == 3) {
            if (force) { drawButton(kBtOff, false, 2); drawButton(kBtOn, false, 2); }
        } else if (isToggleRow(advanced_, r)) {
            drawButtonLabel(toggleAt(r), v, strcmp(v, "ON") == 0 || strcmp(v, "MULTI") == 0, 2);
        } else {
            if (force) { drawButton(minusAt(r)); drawButton(plusAt(r)); }
            display::text(kValX, y + 6, v, theme::ACCENT, theme::BG, 2, kPlusX - kValX - 2);
        }
    }
    if (advanced_ && force) {
        drawButton(kRestart, false, 1);
        drawButton(kCalib, false, 1);
        drawButton(kDefaults, false, 1);
    }
}

void ConfigScreen::drawFooter(bool force) {
    const bool dirty = settings::dirty();
    if (force || dirty != lastDirty_) {
        drawButtonLabel(kSave, dirty ? "GUARDAR *" : "GUARDAR", dirty, 2);
        drawButton(kRevert, false, 2);
        lastDirty_ = dirty;
    }
    RadarSnapshot rs;
    radarModel::snapshot(rs);
    const char* msg = "";
    uint16_t col = theme::MUTED;
    switch (rs.info.cmdState) {
        case RadarCmdState::BUSY:     msg = "Radar: enviando comando..."; break;
        case RadarCmdState::OK:       msg = "Radar: comando OK"; col = theme::ACCENT; break;
        case RadarCmdState::NO_REPLY: msg = "Radar: sin respuesta (TX GPIO18 cableado?)";
                                      col = theme::ERROR; break;
        default: break;
    }
    if (!advanced_) msg = dirty ? "Cambios sin guardar (ya aplicados)" : "";
    if (!force && strcmp(msg, footer_) == 0) return;
    strncpy(footer_, msg, sizeof footer_ - 1);
    footer_[sizeof footer_ - 1] = '\0';
    display::text(6, 196, msg, col, theme::BG, 1, SCREEN_W - 12);
}

void ConfigScreen::update(uint32_t) {
    const uint32_t rev = settings::revision();
    const uint32_t seq = radarModel::seq();
    if (rev != lastRev_) { lastRev_ = rev; drawRows(false); drawFooter(false); }
    if (seq != lastRadarSeq_) {           /* modo del radar / estado de comando */
        lastRadarSeq_ = seq;
        if (advanced_) drawRows(false);
        drawFooter(false);
    }
}

void ConfigScreen::tapBasic(int16_t x, int16_t y, SettingsData& s) {
    for (uint8_t r = 0; r < kBasicRows; r++) {
        int dir = minusAt(r).contains(x, y) ? -1 : (plusAt(r).contains(x, y) ? 1 : 0);
        if (r <= 2 && dir != 0) {
            if (r == 0) s.rangeMm = (uint16_t)(s.rangeMm + dir * (int)kRangeStepMm);
            if (r == 1) s.smoothing = (uint8_t)(s.smoothing == 0 && dir < 0 ? 0 : s.smoothing + dir);
            if (r == 2) s.holdMs = (uint16_t)(s.holdMs == 0 && dir < 0 ? 0 : s.holdMs + dir * (int)kHoldStepMs);
            return;
        }
        if (r >= 3 && toggleAt(r).contains(x, y)) {
            if (r == 3) s.trails = !s.trails;
            else        s.labels = !s.labels;
            return;
        }
    }
}

void ConfigScreen::tapAdvanced(int16_t x, int16_t y, SettingsData& s) {
    if (toggleAt(0).contains(x, y)) { s.mirrorX = !s.mirrorX; return; }
    if (toggleAt(1).contains(x, y)) { s.wifiEnabled = !s.wifiEnabled; return; }
    if (toggleAt(2).contains(x, y)) {
        RadarSnapshot rs;
        radarModel::snapshot(rs);
        radarTask::post(rs.info.trackingMode == 2 ? RadarCommand::SET_SINGLE : RadarCommand::SET_MULTI);
        return;
    }
    if (kBtOff.contains(x, y))    { radarTask::post(RadarCommand::BLUETOOTH_OFF); return; }
    if (kBtOn.contains(x, y))     { radarTask::post(RadarCommand::BLUETOOTH_ON); return; }
    if (kRestart.contains(x, y))  { radarTask::post(RadarCommand::RESTART); return; }
    if (kCalib.contains(x, y))    { ui::go(ScreenId::CALIB); return; }
    if (kDefaults.contains(x, y)) { s = defaultSettings(); return; }
}

void ConfigScreen::onTap(int16_t x, int16_t y) {
    if (kTabBasic.contains(x, y) || kTabAdv.contains(x, y)) {
        bool adv = kTabAdv.contains(x, y);
        if (adv == advanced_) return;
        advanced_ = adv;
        memset(values_, 0, sizeof values_);
        drawTabs();
        drawRows(true);
        drawFooter(true);
        return;
    }
    if (kSave.contains(x, y))   { settings::save(); drawFooter(false); return; }
    if (kRevert.contains(x, y)) { settings::revert(); return; }

    SettingsData s = settings::get();
    if (advanced_) tapAdvanced(x, y, s);
    else           tapBasic(x, y, s);
    settings::set(s);      /* sanea (limites) y sube la revision si cambia */
}
