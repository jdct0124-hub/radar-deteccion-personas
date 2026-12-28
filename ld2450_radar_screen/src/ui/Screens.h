/*
 * Screens.h — Las pantallas concretas. Cada una solo conoce el modelo del
 * radar, los ajustes y el estado del sistema; nunca pasa por HTTP (todo vive
 * en el mismo micro, ver arquitectura en README.md).
 */
#ifndef SCREENS_H
#define SCREENS_H

#include "../display/RadarRenderer.h"
#include "../display/TouchCalib.h"
#include "../storage/SettingsData.h"
#include "Ui.h"
#include "Widgets.h"

class HomeScreen : public Screen {
public:
    const char* title() const override { return "LD2450 HMI"; }
    void enter() override;
    void update(uint32_t nowMs) override;
    void onTap(int16_t x, int16_t y) override;

private:
    void drawInfo(bool force);
    uint32_t lastMs_ = 0;
    char     cache_[4][48] = {};
};

class RadarScreen : public Screen {
public:
    explicit RadarScreen(bool fullscreen) : fullscreen_(fullscreen) {}
    const char* title() const override { return "RADAR"; }
    ScreenId parent() const override { return fullscreen_ ? ScreenId::RADAR : ScreenId::HOME; }
    bool hasStatusBar() const override { return !fullscreen_; }
    void enter() override;
    void update(uint32_t nowMs) override;
    void onTap(int16_t x, int16_t y) override;

private:
    void drawTable(const RadarSnapshot& s, bool force);
    bool          fullscreen_;
    RadarRenderer renderer_;
    uint32_t      lastSeq_ = 0, lastRev_ = 0, lastFrameMs_ = 0, lastTableMs_ = 0;
    bool          needFull_ = true;
    char          rows_[3][54] = {};
    /* metricas de render */
    uint32_t      fpsWindowMs_ = 0, frames_ = 0, sumUs_ = 0, maxUs_ = 0;
};

class ConfigScreen : public Screen {
public:
    const char* title() const override { return "AJUSTES"; }
    void enter() override;
    void update(uint32_t nowMs) override;
    void onTap(int16_t x, int16_t y) override;

private:
    void drawTabs();
    void drawRows(bool force);
    void drawFooter(bool force);
    void tapBasic(int16_t x, int16_t y, SettingsData& s);
    void tapAdvanced(int16_t x, int16_t y, SettingsData& s);
    bool     advanced_ = false;
    uint32_t lastRev_ = 0, lastRadarSeq_ = 0;
    char     values_[6][14] = {};
    char     footer_[40] = "";
    bool     lastDirty_ = false;
};

class DiagScreen : public Screen {
public:
    const char* title() const override { return "DIAGNOSTICO"; }
    void enter() override;
    void update(uint32_t nowMs) override;
    void onTap(int16_t, int16_t) override {}

private:
    void line(uint8_t col, uint8_t row, const char* key, const char* val, uint16_t color);
    uint32_t lastMs_ = 0;
};

class CalibScreen : public Screen {
public:
    static constexpr uint8_t kPoints = 5;
    const char* title() const override { return "CALIBRAR"; }
    ScreenId parent() const override { return ScreenId::CONFIG; }
    /* Sin barra: con la calibracion vieja un toque en la cruz de arriba a la
     * izquierda podia caer en "<" y abandonar la pantalla. */
    bool hasStatusBar() const override { return false; }
    void enter() override;
    void leave() override;
    void update(uint32_t nowMs) override;
    void onTap(int16_t x, int16_t y) override;
    void onPress(int16_t x, int16_t y) override;

private:
    enum class Phase : uint8_t { POINTS, TEST, NO_TOUCH };
    void startPoints();
    void drawCross(uint8_t idx, uint16_t color);
    void samplePoint(uint32_t now);
    void finishPoints();
    void startTest(float residual);

    Phase    phase_ = Phase::POINTS;
    uint8_t  idx_ = 0;
    int32_t  sumX_ = 0, sumY_ = 0;
    uint8_t  count_ = 0, skip_ = 0;
    uint32_t blockUntil_ = 0;
    RawPoint raw_[kPoints] = {};
    Affine   previous_ = {};
    bool     saved_ = false;
    int16_t  lastDotX_ = -1, lastDotY_ = -1;
};

#endif  // SCREENS_H
