// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// The tiny drawing surface both platforms implement. All units are logical
// pixels; the platform applies the scale factor.
#pragma once
#include <cstdint>
#include <string>

namespace bb {

struct Color {
    uint8_t r = 0, g = 0, b = 0, a = 255;
};

inline Color rgb(uint32_t hex, int a = 255) {
    return {uint8_t(hex >> 16), uint8_t(hex >> 8), uint8_t(hex), uint8_t(a)};
}
inline Color fade(Color c, float f) {
    c.a = uint8_t(c.a * f);
    return c;
}

struct Rect {
    float x = 0, y = 0, w = 0, h = 0;
    bool contains(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct Point {
    float x, y;
};

enum class Align { Left, Center, Right };

class Canvas {
public:
    virtual ~Canvas() = default;
    virtual void fillRoundRect(Rect r, float radius, Color c) = 0;
    virtual void strokeRoundRect(Rect r, float radius, float width, Color c) = 0;
    virtual void fillCircle(float cx, float cy, float radius, Color c) = 0;
    // Degrees, 0 = three o'clock, clockwise. Round caps.
    virtual void arc(float cx, float cy, float radius, float start, float sweep, float width, Color c) = 0;
    // Round caps and joins.
    virtual void polyline(const Point* p, int count, float width, Color c) = 0;
    virtual void fillPolygon(const Point* p, int count, Color c) = 0;
    // Single line, vertically centred in r, ellipsised when too wide.
    virtual void text(const std::string& utf8, Rect r, float size, bool bold, Color c, Align align) = 0;
    virtual float textWidth(const std::string& utf8, float size, bool bold) = 0;
};

} // namespace bb
