/*
 * Theme.h — Paleta RGB565. Es la misma de la interfaz web (verde fosforo sobre
 * negro), para que TFT y navegador se reconozcan como el mismo producto.
 */
#ifndef THEME_H
#define THEME_H

#include <stdint.h>

constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

namespace theme {
constexpr uint16_t BG        = rgb565(0x00, 0x00, 0x00);
constexpr uint16_t PANEL     = rgb565(0x0E, 0x1A, 0x16);
constexpr uint16_t GRID      = rgb565(0x16, 0x30, 0x2A);
constexpr uint16_t EDGE      = rgb565(0x1F, 0x3D, 0x33);
constexpr uint16_t LABEL     = rgb565(0x3A, 0x6E, 0x5C);
constexpr uint16_t ACCENT    = rgb565(0x27, 0xE5, 0x8B);
constexpr uint16_t TEXT      = rgb565(0xCF, 0xE9, 0xDF);
constexpr uint16_t MUTED     = rgb565(0x7A, 0x93, 0x8A);
constexpr uint16_t APPROACH  = rgb565(0xFF, 0x5A, 0x5A);   /* v < 0 */
constexpr uint16_t RECEDE    = rgb565(0x27, 0xE5, 0x8B);   /* v > 0 */
constexpr uint16_t STILL     = rgb565(0xFF, 0xD2, 0x3F);   /* v = 0 */
constexpr uint16_t HELD      = rgb565(0x55, 0x66, 0x60);
constexpr uint16_t WARN      = rgb565(0xFF, 0xA0, 0x30);
constexpr uint16_t ERROR     = rgb565(0xFF, 0x4A, 0x4A);
constexpr uint16_t BUTTON    = rgb565(0x12, 0x2A, 0x22);
constexpr uint16_t BUTTON_HI = rgb565(0x1E, 0x5C, 0x44);
}  // namespace theme

#endif  // THEME_H
