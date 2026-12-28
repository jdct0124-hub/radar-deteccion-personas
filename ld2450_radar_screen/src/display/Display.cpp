#include "Display.h"

#include <SPI.h>
#include <string.h>

#include "../config/Config.h"

namespace display {

namespace {
Adafruit_ILI9341 s_tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
uint8_t          s_mode = 0;
}

bool begin() {
    SPI.begin(PIN_SPI_SCK, PIN_SPI_MISO, PIN_SPI_MOSI, -1);
    s_tft.begin(TFT_SPI_HZ);
    s_tft.setRotation(TFT_ROTATION);
    s_tft.fillScreen(0);
    s_tft.setTextWrap(false);
    s_mode = s_tft.readcommand8(ILI9341_RDMODE);
    return s_mode != 0x00 && s_mode != 0xFF;
}

Adafruit_ILI9341& tft() { return s_tft; }

uint8_t modeRegister() { return s_mode; }

void pushRect(const uint16_t* buf, int16_t bufW, int16_t x, int16_t y, int16_t w, int16_t h) {
    if (w <= 0 || h <= 0) return;
    s_tft.startWrite();
    s_tft.setAddrWindow(x, y, w, h);
    for (int16_t r = 0; r < h; r++) {
        /* writePixels no modifica el buffer en hardware SPI (el swap de bytes
         * lo hace el driver al copiar al FIFO); la API no es const. */
        s_tft.writePixels(const_cast<uint16_t*>(buf + (int32_t)(y + r) * bufW + x),
                          (uint32_t)w, true, false);
    }
    s_tft.endWrite();
}

void text(int16_t x, int16_t y, const char* s, uint16_t fg, uint16_t bg,
          uint8_t size, int16_t width) {
    s_tft.setTextSize(size);
    s_tft.setTextColor(fg, bg);
    s_tft.setCursor(x, y);
    const int16_t cw = 6 * size;
    int16_t maxChars = width > 0 ? width / cw : 64;
    int16_t n = 0;
    for (; s[n] && n < maxChars; n++) s_tft.write((uint8_t)s[n]);
    if (width > 0) {
        int16_t used = n * cw;
        if (used < width) s_tft.fillRect(x + used, y, width - used, 8 * size, bg);
    }
}

}  // namespace display
