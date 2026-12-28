#include "FrameCanvas.h"

#include <esp_heap_caps.h>
#include <string.h>

#include "../config/Config.h"
#include "Display.h"

Rect rectUnion(const Rect& a, const Rect& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    int16_t x0 = a.x < b.x ? a.x : b.x;
    int16_t y0 = a.y < b.y ? a.y : b.y;
    int16_t x1 = (a.x + a.w) > (b.x + b.w) ? (a.x + a.w) : (b.x + b.w);
    int16_t y1 = (a.y + a.h) > (b.y + b.h) ? (a.y + a.h) : (b.y + b.h);
    return Rect{x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
}

Rect rectClip(const Rect& r, const Rect& b) {
    int16_t x0 = r.x > b.x ? r.x : b.x;
    int16_t y0 = r.y > b.y ? r.y : b.y;
    int16_t x1 = (r.x + r.w) < (b.x + b.w) ? (r.x + r.w) : (b.x + b.w);
    int16_t y1 = (r.y + r.h) < (b.y + b.h) ? (r.y + r.h) : (b.y + b.h);
    if (x1 <= x0 || y1 <= y0) return Rect{0, 0, 0, 0};
    return Rect{x0, y0, (int16_t)(x1 - x0), (int16_t)(y1 - y0)};
}

bool FrameCanvas::allocate() {
    if (buffer) return true;
    size_t bytes = (size_t)width() * height() * sizeof(uint16_t);
    buffer = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    psram_ = buffer != nullptr;
    if (!buffer) buffer = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT));
    if (!buffer) return false;
    memset(buffer, 0, bytes);
    if (psram_) bg_ = static_cast<uint16_t*>(heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return true;
}

void FrameCanvas::copyRect(uint16_t* dst, const uint16_t* src, const Rect& r) {
    Rect c = rectClip(r, Rect{0, 0, (int16_t)width(), (int16_t)height()});
    if (c.empty() || !dst || !src) return;
    const int32_t w = width();
    for (int16_t y = c.y; y < c.y + c.h; y++)
        memcpy(dst + y * w + c.x, src + y * w + c.x, (size_t)c.w * sizeof(uint16_t));
}

void FrameCanvas::saveBackground(const Rect& r) { copyRect(bg_, buffer, r); }

void FrameCanvas::restoreBackground(const Rect& r) { copyRect(buffer, bg_, r); }

void FrameCanvas::push(const Rect& r) const {
    Rect c = rectClip(r, Rect{0, 0, (int16_t)width(), (int16_t)height()});
    if (c.empty() || !buffer) return;
    display::pushRect(buffer, (int16_t)width(), c.x, c.y, c.w, c.h);
}

FrameCanvas& frameCanvas() {
    static FrameCanvas c(SCREEN_W, SCREEN_H);
    return c;
}
