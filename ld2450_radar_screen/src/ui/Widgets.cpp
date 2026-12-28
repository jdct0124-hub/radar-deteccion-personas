#include "Widgets.h"

#include <stdio.h>
#include <string.h>

#include "../config/Config.h"
#include "../display/Display.h"
#include "../display/Theme.h"
#include "../radar/RadarModel.h"
#include "../system/SystemState.h"

void drawButtonLabel(const Button& b, const char* label, bool highlight, uint8_t size) {
    Adafruit_ILI9341& t = display::tft();
    uint16_t bg = highlight ? theme::BUTTON_HI : theme::BUTTON;
    t.fillRoundRect(b.x, b.y, b.w, b.h, 6, bg);
    t.drawRoundRect(b.x, b.y, b.w, b.h, 6, highlight ? theme::ACCENT : theme::EDGE);
    /* hasta dos lineas separadas por '\n' */
    const char* nl = strchr(label, '\n');
    char line1[24];
    size_t n1 = nl ? (size_t)(nl - label) : strlen(label);
    if (n1 >= sizeof line1) n1 = sizeof line1 - 1;
    memcpy(line1, label, n1);
    line1[n1] = '\0';
    const char* line2 = nl ? nl + 1 : nullptr;
    const int16_t ch = 8 * size, cw = 6 * size;
    int16_t total = line2 ? 2 * ch + 4 : ch;
    int16_t y = b.y + (b.h - total) / 2;
    t.setTextSize(size);
    t.setTextColor(theme::TEXT, bg);
    t.setCursor(b.x + (b.w - (int16_t)strlen(line1) * cw) / 2, y);
    t.print(line1);
    if (line2) {
        t.setCursor(b.x + (b.w - (int16_t)strlen(line2) * cw) / 2, y + ch + 4);
        t.print(line2);
    }
}

void drawButton(const Button& b, bool highlight, uint8_t size) {
    drawButtonLabel(b, b.label, highlight, size);
}

void formatUptime(uint32_t s, char* out, uint8_t cap) {
    uint32_t d = s / 86400, h = (s / 3600) % 24, m = (s / 60) % 60;
    if (d) snprintf(out, cap, "%lud %02lu:%02lu", (unsigned long)d, (unsigned long)h, (unsigned long)m);
    else   snprintf(out, cap, "%lu:%02lu:%02lu", (unsigned long)h, (unsigned long)m, (unsigned long)(s % 60));
}

namespace statusBar {

namespace {
bool     s_back = false;
char     s_radar[16] = "";
char     s_wifi[12]  = "";
char     s_tgt[6]    = "";

constexpr int16_t kRightX = 196;   /* inicio de la zona de estado */

void field(int16_t x, int16_t w, char* cache, size_t cap, const char* val, uint16_t fg, bool force) {
    if (!force && strncmp(cache, val, cap) == 0) return;
    strncpy(cache, val, cap - 1);
    cache[cap - 1] = '\0';
    display::text(x, 7, val, fg, theme::PANEL, 1, w);
}
}  // namespace

void draw(const char* title, bool back) {
    Adafruit_ILI9341& t = display::tft();
    s_back = back;
    t.fillRect(0, 0, SCREEN_W, kStatusBarH, theme::PANEL);
    t.drawFastHLine(0, kStatusBarH - 1, SCREEN_W, theme::EDGE);
    int16_t x = 6;
    if (back) {
        display::text(8, 3, "<", theme::ACCENT, theme::PANEL, 2);
        t.drawFastVLine(kBackW - 4, 3, kStatusBarH - 7, theme::EDGE);
        x = kBackW + 2;
    }
    display::text(x, 3, title, theme::ACCENT, theme::PANEL, 2, kRightX - x - 4);
    refresh(true);
}

void refresh(bool force) {
    RadarSnapshot s;
    radarModel::snapshot(s);
    char buf[16];
    uint16_t col = s.link == RadarLink::OK ? theme::ACCENT
                 : s.link == RadarLink::WAITING ? theme::WARN : theme::ERROR;
    if (s.info.simulated) col = theme::WARN;
    snprintf(buf, sizeof buf, "R:%s", s.info.simulated ? "SIM" : (s.link == RadarLink::OK ? "OK" : "--"));
    field(kRightX, 30, s_radar, sizeof s_radar, buf, col, force);

    SystemState& st = sys();
    WifiState w = st.wifi.load();
    if (w == WifiState::AP_READY) snprintf(buf, sizeof buf, "AP:%u", (unsigned)st.apClients.load());
    else snprintf(buf, sizeof buf, "WiFi %s", w == WifiState::FAIL ? "ERR" : "OFF");
    field(kRightX + 36, 54, s_wifi, sizeof s_wifi, buf,
          w == WifiState::AP_READY ? theme::TEXT : (w == WifiState::FAIL ? theme::ERROR : theme::MUTED), force);

    snprintf(buf, sizeof buf, "T:%u", (unsigned)s.present);
    field(kRightX + 94, 26, s_tgt, sizeof s_tgt, buf, theme::TEXT, force);
}

bool backHit(int16_t x, int16_t y) {
    return s_back && x < kBackW + 6 && y < kStatusBarH + 6;
}

}  // namespace statusBar
