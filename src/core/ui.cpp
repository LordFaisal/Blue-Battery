// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
#include "ui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace bb {

static const uint32_t ACCENTS[8] = {0x4C8DFF, 0x7C6CFF, 0xD06BFF, 0xFF5C8A,
                                    0xFF8A3D, 0xF2B824, 0x2ECC8F, 0x22C3D6};

Palette makePalette(const Config& c, bool systemDark) {
    int theme = c.theme;
    if (theme == THEME_AUTO) theme = systemDark ? THEME_DARK : THEME_LIGHT;
    Palette p;
    if (theme == THEME_LIGHT) {
        p = {false, rgb(0xF6F7F9), rgb(0xFFFFFF), rgb(0x15181E), rgb(0x667085), rgb(0x15181E, 28),
             rgb(0x15181E, 28), {}};
    } else if (theme == THEME_BLACK) {
        p = {true, rgb(0x000000), rgb(0x101114), rgb(0xF4F5F7), rgb(0x8B909B), rgb(0xFFFFFF, 30),
             rgb(0xFFFFFF, 26), {}};
    } else {
        p = {true, rgb(0x1B1E25), rgb(0x272B34), rgb(0xF2F4F8), rgb(0x9AA2B1), rgb(0xFFFFFF, 30),
             rgb(0xFFFFFF, 24), {}};
    }
    p.accent = rgb(ACCENTS[c.accent & 7]);
    return p;
}

Color levelColor(const Palette& p, const Config& c, const Device& d) {
    if (!d.connected || d.battery < 0) return p.sub;
    if (d.battery <= c.lowThreshold && !d.charging) return rgb(0xF2555A);
    if (c.levelColors) {
        if (d.charging) return rgb(0x2ECC8F);
        if (d.battery <= c.lowThreshold + 20) return rgb(0xF2A93B);
    }
    return p.accent;
}

static std::string percentText(const Device& d) {
    if (d.battery < 0) return "\xE2\x80\x94"; // em dash
    char b[16];
    snprintf(b, sizeof b, "%d%%", d.battery);
    return b;
}

static std::string statusText(const Config& c, const Device& d) {
    if (!d.connected) return "Disconnected";
    if (d.charging) return d.battery >= 100 ? "Fully charged" : "Charging";
    if (d.battery < 0) return "Connected \xC2\xB7 no battery info";
    if (d.battery <= c.lowThreshold) return "Low battery";
    return "Connected";
}

// ------------------------------------------------------------------ icons

void drawDeviceIcon(Canvas& cv, Kind kind, Rect box, Color col) {
    const float u = std::min(box.w, box.h) / 24.0f;
    const float ox = box.x + (box.w - 24 * u) / 2, oy = box.y + (box.h - 24 * u) / 2;
    const float w = 1.8f * u;
    auto X = [&](float v) { return ox + v * u; };
    auto Y = [&](float v) { return oy + v * u; };
    auto rr = [&](float x, float y, float bw, float bh, float r) {
        cv.strokeRoundRect({X(x), Y(y), bw * u, bh * u}, r * u, w, col);
    };
    auto fr = [&](float x, float y, float bw, float bh, float r) {
        cv.fillRoundRect({X(x), Y(y), bw * u, bh * u}, r * u, col);
    };
    auto line = [&](float x1, float y1, float x2, float y2) {
        Point p[2] = {{X(x1), Y(y1)}, {X(x2), Y(y2)}};
        cv.polyline(p, 2, w, col);
    };
    auto dot = [&](float x, float y, float r) { cv.fillCircle(X(x), Y(y), r * u, col); };

    switch (kind) {
    case Kind::Headphones:
        cv.arc(X(12), Y(12.5f), 8 * u, 180, 180, w, col);
        line(4, 12.5f, 4, 15);
        line(20, 12.5f, 20, 15);
        fr(3, 13.5f, 4.6f, 7, 2);
        fr(16.4f, 13.5f, 4.6f, 7, 2);
        break;
    case Kind::Speaker:
        rr(6, 3, 12, 18, 3);
        cv.arc(X(12), Y(14.5f), 3.2f * u, 0, 360, w, col);
        dot(12, 7.4f, 1.3f);
        break;
    case Kind::Mouse:
        rr(6.5f, 3, 11, 18, 5.5f);
        line(12, 6.5f, 12, 10);
        break;
    case Kind::Keyboard:
        rr(2.5f, 6, 19, 12, 2.5f);
        for (int i = 0; i < 4; i++) dot(6.4f + i * 3.75f, 10, 1.0f);
        line(8, 14.3f, 16, 14.3f);
        break;
    case Kind::Gamepad: {
        rr(2.5f, 7, 19, 11, 5.5f);
        line(6.4f, 12.5f, 10.2f, 12.5f);
        line(8.3f, 10.6f, 8.3f, 14.4f);
        dot(15, 13.6f, 1.15f);
        dot(17.2f, 11.2f, 1.15f);
        break;
    }
    case Kind::Phone:
        rr(7, 2.5f, 10, 19, 2.8f);
        line(10.8f, 18.4f, 13.2f, 18.4f);
        break;
    case Kind::Watch:
        rr(6.5f, 6.5f, 11, 11, 3.5f);
        line(9, 6, 9.6f, 2.8f);
        line(15, 6, 14.4f, 2.8f);
        line(9, 18, 9.6f, 21.2f);
        line(15, 18, 14.4f, 21.2f);
        line(12, 9.6f, 12, 12.2f);
        line(12, 12.2f, 14, 13.2f);
        break;
    case Kind::Pen:
        line(5, 19, 16.5f, 7.5f);
        line(16.5f, 7.5f, 19, 5);
        line(5, 19, 8, 18.4f);
        break;
    default: { // Bluetooth rune
        Point p[6] = {{X(7), Y(7.5f)}, {X(17), Y(16.5f)}, {X(12), Y(21)},
                      {X(12), Y(3)},   {X(17), Y(7.5f)},  {X(7), Y(16.5f)}};
        cv.polyline(p, 6, w, col);
        break;
    }
    }
}

static void drawBolt(Canvas& cv, float x, float y, float h, Color c) {
    float u = h / 10.0f;
    Point p[6] = {{x + 4.2f * u, y},          {x, y + 5.8f * u},          {x + 2.9f * u, y + 5.8f * u},
                  {x + 1.9f * u, y + 10 * u}, {x + 6.4f * u, y + 3.9f * u}, {x + 3.4f * u, y + 3.9f * u}};
    cv.fillPolygon(p, 6, c);
}

static void drawBar(Canvas& cv, Rect r, const Palette& p, int percent, Color fill) {
    cv.fillRoundRect(r, r.h / 2, p.track);
    if (percent <= 0) return;
    float w = std::max(r.h, r.w * std::min(percent, 100) / 100.0f);
    cv.fillRoundRect({r.x, r.y, w, r.h}, r.h / 2, fill);
}

static void drawBackground(Canvas& cv, const Config& c, const Palette& p, Size s) {
    float rad = std::min(float(c.radius), std::min(s.w, s.h) / 2);
    cv.fillRoundRect({0, 0, s.w, s.h}, rad, fade(p.bg, c.opacity / 100.0f));
    cv.strokeRoundRect({0.5f, 0.5f, s.w - 1, s.h - 1}, rad, 1, p.border);
}

// ----------------------------------------------------------------- widget

static const float LIST_W = 288, LIST_W_SLIM = 150, ROW_H = 56, PAD = 10;
static const float RING_CELL = 78, COMPACT_H = 40;

static float compactItemWidth(Canvas& cv, const Config& c, const Device& d, bool names) {
    float w = 20;
    if (names) w += 6 + std::min(110.0f, cv.textWidth(d.name, 12, false));
    if (c.showPercent) w += 6 + cv.textWidth(percentText(d), 13, true);
    else w += 6 + 26; // mini bar
    if (d.charging) w += 10;
    return w;
}

static float drawCompactItem(Canvas& cv, const Config& c, const Palette& p, const Device& d, float x, float cy,
                             bool names) {
    Color lc = levelColor(p, c, d);
    float start = x;
    drawDeviceIcon(cv, d.kind, {x, cy - 10, 20, 20}, d.connected ? p.text : p.sub);
    x += 20;
    if (names) {
        float tw = std::min(110.0f, cv.textWidth(d.name, 12, false));
        x += 6;
        cv.text(d.name, {x, cy - 10, tw + 1, 20}, 12, false, p.sub, Align::Left);
        x += tw;
    }
    x += 6;
    if (c.showPercent) {
        std::string t = percentText(d);
        float tw = cv.textWidth(t, 13, true);
        cv.text(t, {x, cy - 10, tw + 2, 20}, 13, true, lc, Align::Left);
        x += tw;
    } else {
        drawBar(cv, {x, cy - 3, 26, 6}, p, d.battery, lc);
        x += 26;
    }
    if (d.charging) {
        drawBolt(cv, x + 3, cy - 5, 10, lc);
        x += 10;
    }
    return x - start;
}

Size widgetSize(Canvas& cv, const Config& c, const std::vector<Device>& v) {
    if (v.empty()) return {230, 64};
    int n = int(v.size());
    if (c.style == STYLE_RINGS) {
        int cols = std::min(n, 4), rows = (n + 3) / 4;
        float cell = 62 + (c.showPercent ? 18 : 0) + (c.showNames ? 16 : 0);
        return {PAD * 2 + cols * RING_CELL, PAD * 2 + rows * cell};
    }
    if (c.style == STYLE_COMPACT) {
        float w = 14;
        for (const auto& d : v) w += compactItemWidth(cv, c, d, c.showNames) + 16;
        return {w - 2, COMPACT_H};
    }
    return {c.showNames ? LIST_W : LIST_W_SLIM, PAD * 2 + n * ROW_H - 4};
}

void drawWidget(Canvas& cv, const Config& c, const Palette& p, const std::vector<Device>& v, Size s) {
    drawBackground(cv, c, p, s);

    if (v.empty()) {
        drawDeviceIcon(cv, Kind::Generic, {16, s.h / 2 - 12, 24, 24}, p.accent);
        cv.text("No devices connected", {50, 13, s.w - 58, 20}, 13, true, p.text, Align::Left);
        cv.text("Right-click for options", {50, 32, s.w - 58, 18}, 11, false, p.sub, Align::Left);
        return;
    }

    if (c.style == STYLE_COMPACT) {
        float x = 14;
        for (const auto& d : v) x += drawCompactItem(cv, c, p, d, x, s.h / 2, c.showNames) + 16;
        return;
    }

    if (c.style == STYLE_RINGS) {
        float cell = 62 + (c.showPercent ? 18 : 0) + (c.showNames ? 16 : 0);
        for (size_t i = 0; i < v.size(); i++) {
            const Device& d = v[i];
            float x = PAD + (i % 4) * RING_CELL, y = PAD + (i / 4) * cell;
            float cx = x + RING_CELL / 2, cy = y + 31;
            Color lc = levelColor(p, c, d);
            cv.arc(cx, cy, 25, 0, 360, 5, p.track);
            if (d.battery > 0) cv.arc(cx, cy, 25, -90, 3.6f * std::min(d.battery, 100), 5, lc);
            drawDeviceIcon(cv, d.kind, {cx - 13, cy - 13, 26, 26}, d.connected ? p.text : p.sub);
            if (d.charging) {
                cv.fillCircle(cx + 19, cy + 19, 8.5f, p.bg);
                drawBolt(cv, cx + 15.8f, cy + 13, 12, lc);
            }
            float ty = y + 61;
            if (c.showPercent) {
                cv.text(percentText(d), {x, ty, RING_CELL, 18}, 13, true, p.text, Align::Center);
                ty += 17;
            }
            if (c.showNames) cv.text(d.name, {x + 3, ty, RING_CELL - 6, 16}, 10.5f, false, p.sub, Align::Center);
        }
        return;
    }

    float y = PAD;
    for (const auto& d : v) {
        Color lc = levelColor(p, c, d);
        float cardR = std::max(4.0f, c.radius - 6.0f);
        cv.fillRoundRect({PAD, y, s.w - PAD * 2, ROW_H - 4}, cardR, fade(p.card, c.opacity / 100.0f));
        cv.fillRoundRect({PAD + 8, y + 8, 36, 36}, std::min(cardR, 11.0f), fade(lc, 0.17f));
        drawDeviceIcon(cv, d.kind, {PAD + 15, y + 15, 22, 22}, lc);
        float tx = PAD + 54, right = s.w - PAD - 12;
        float pw = 0;
        if (c.showPercent) {
            std::string t = percentText(d);
            pw = cv.textWidth(t, 15, true) + 2;
            cv.text(t, {right - pw, y + 6, pw, 22}, 15, true, p.text, Align::Right);
        }
        if (d.charging) {
            drawBolt(cv, right - pw - 11, y + 11, 12, lc);
            pw += 15;
        }
        if (c.showNames) {
            cv.text(d.name, {tx, y + 7, right - tx - pw - 6, 20}, 13, true, d.connected ? p.text : p.sub,
                    Align::Left);
            cv.text(statusText(c, d), {tx, y + 25, right - tx, 16}, 10.5f, false, p.sub, Align::Left);
            drawBar(cv, {tx, y + 43, right - tx, 4}, p, d.battery, lc);
        } else {
            drawBar(cv, {tx, y + (c.showPercent ? 36.0f : 23.0f), right - tx, 6}, p, d.battery, lc);
        }
        y += ROW_H;
    }
}

Size stripSize(Canvas& cv, const Config& c, const std::vector<Device>& v, float height) {
    if (v.empty()) return {36, height};
    float w = 10;
    for (const auto& d : v) w += compactItemWidth(cv, c, d, c.taskbarNames) + 14;
    return {w - 4, height};
}

void drawStrip(Canvas& cv, const Config& c, const Palette& p, const std::vector<Device>& v, Size s, bool hover) {
    // Alpha 1 keeps the whole strip clickable while looking transparent.
    cv.fillRoundRect({0, 0, s.w, s.h}, 0, {0, 0, 0, 1});
    if (hover) cv.fillRoundRect({1, 4, s.w - 2, s.h - 8}, 6, p.dark ? rgb(0xFFFFFF, 22) : rgb(0xFFFFFF, 150));
    float cy = s.h / 2;
    if (v.empty()) {
        drawDeviceIcon(cv, Kind::Generic, {s.w / 2 - 10, cy - 10, 20, 20}, p.sub);
        return;
    }
    float x = 10;
    for (const auto& d : v) x += drawCompactItem(cv, c, p, d, x, cy, c.taskbarNames) + 14;
}

// --------------------------------------------------------------- settings

namespace {

struct PanelDraw {
    Canvas& cv;
    PanelState& st;
    const Palette& p;

    void hit(Rect r, Action a, int value = 0) { st.hits.push_back({r, a, value, false, 0, 0}); }

    void label(const char* t, float y) { cv.text(t, {20, y, 200, 18}, 11, true, p.sub, Align::Left); }

    void segmented(float y, const char* const* names, const int* values, int n, int current, Action a) {
        Rect r{20, y, PANEL_W - 40, 32};
        cv.fillRoundRect(r, 9, p.card);
        cv.strokeRoundRect(r, 9, 1, p.border);
        float w = (r.w - 6) / n;
        for (int i = 0; i < n; i++) {
            Rect cell{r.x + 3 + i * w, r.y + 3, w, r.h - 6};
            bool on = values[i] == current;
            if (on) cv.fillRoundRect(cell, 7, p.accent);
            cv.text(names[i], cell, 12, on, on ? rgb(0xFFFFFF) : p.text, Align::Center);
            hit(cell, a, values[i]);
        }
    }

    void switchAt(float x, float y, bool on) {
        cv.fillRoundRect({x, y, 38, 21}, 10.5f, on ? p.accent : p.track);
        cv.fillCircle(on ? x + 27.5f : x + 10.5f, y + 10.5f, 7.5f, rgb(0xFFFFFF));
    }

    void toggle(float y, const char* name, bool on, Action a, const char* hint = nullptr) {
        float h = hint ? 46.0f : 36.0f;
        cv.text(name, {20, y + (hint ? 4.0f : 8.0f), 280, 20}, 13, false, p.text, Align::Left);
        if (hint) cv.text(hint, {20, y + 23, 290, 16}, 10.5f, false, p.sub, Align::Left);
        switchAt(PANEL_W - 58, y + (h - 21) / 2, on);
        hit({14, y, PANEL_W - 28, h}, a);
    }

    void slider(float y, const char* name, int value, int lo, int hi, const char* unit, Action a) {
        cv.text(name, {20, y, 90, 30}, 13, false, p.text, Align::Left);
        Rect track{108, y + 12.5f, 196, 5};
        float f = float(value - lo) / float(hi - lo);
        cv.fillRoundRect(track, 2.5f, p.track);
        cv.fillRoundRect({track.x, track.y, std::max(5.0f, track.w * f), track.h}, 2.5f, p.accent);
        cv.fillCircle(track.x + track.w * f, y + 15, 8, rgb(0xFFFFFF));
        cv.arc(track.x + track.w * f, y + 15, 8, 0, 360, 2, p.accent);
        char b[16];
        snprintf(b, sizeof b, "%d%s", value, unit);
        cv.text(b, {PANEL_W - 70, y, 50, 30}, 12, false, p.sub, Align::Right);
        st.hits.push_back({{track.x - 8, y, track.w + 16, 30}, a, 0, true, lo, hi});
    }

    void button(Rect r, const char* name, bool primary, Action a) {
        cv.fillRoundRect(r, 9, primary ? p.accent : p.card);
        if (!primary) cv.strokeRoundRect(r, 9, 1, p.border);
        cv.text(name, r, 12.5f, true, primary ? rgb(0xFFFFFF) : p.text, Align::Center);
        hit(r, a);
    }
};

const int DEVICE_ROWS = 8;

} // namespace

void drawPanel(Canvas& cv, PanelState& st, const Config& c, const Palette& p, const std::vector<Device>& all) {
    st.hits.clear();
    PanelDraw d{cv, st, p};

    cv.fillRoundRect({0, 0, PANEL_W, PANEL_H}, 14, p.bg);
    cv.strokeRoundRect({0.5f, 0.5f, PANEL_W - 1, PANEL_H - 1}, 14, 1, p.border);

    cv.fillRoundRect({18, 13, 28, 28}, 9, p.accent);
    drawDeviceIcon(cv, Kind::Generic, {22, 17, 20, 20}, rgb(0xFFFFFF));
    cv.text("Blue Battery", {56, 13, 220, 28}, 16, true, p.text, Align::Left);
    Point x1[2] = {{PANEL_W - 33, 22}, {PANEL_W - 23, 32}}, x2[2] = {{PANEL_W - 23, 22}, {PANEL_W - 33, 32}};
    cv.polyline(x1, 2, 1.8f, p.sub);
    cv.polyline(x2, 2, 1.8f, p.sub);
    d.hit({PANEL_W - 46, 10, 36, 34}, ACT_CLOSE);

    const char* tabs[] = {"Appearance", "Behavior", "Devices"};
    const int tabv[] = {0, 1, 2};
    d.segmented(56, tabs, tabv, 3, st.tab, ACT_TAB);

    float y = 104;
    if (st.tab == 0) {
        if (st.taskbarSupported) {
            d.label("PLACEMENT", y);
            const char* n[] = {"Floating widget", "Taskbar"};
            const int v[] = {MODE_FLOATING, MODE_TASKBAR};
            d.segmented(y + 21, n, v, 2, c.mode, ACT_MODE);
            y += 63;
        }
        if (st.taskbarSupported && c.mode == MODE_TASKBAR) {
            d.label("TASKBAR POSITION", y);
            const char* n[] = {"Next to tray", "Left edge"};
            const int v[] = {0, 1};
            d.segmented(y + 21, n, v, 2, c.taskbarLeft, ACT_TASKBAR_SIDE);
        } else {
            d.label("STYLE", y);
            const char* n[] = {"List", "Rings", "Compact"};
            const int v[] = {STYLE_LIST, STYLE_RINGS, STYLE_COMPACT};
            d.segmented(y + 21, n, v, 3, c.style, ACT_STYLE);
        }
        y += 63;
        d.label("THEME", y);
        const char* tn[] = {"Auto", "Dark", "Light", "Black"};
        const int tv[] = {THEME_AUTO, THEME_DARK, THEME_LIGHT, THEME_BLACK};
        d.segmented(y + 21, tn, tv, 4, c.theme, ACT_THEME);
        y += 63;
        d.label("ACCENT", y);
        for (int i = 0; i < 8; i++) {
            float cx = 33 + i * ((PANEL_W - 66) / 7.0f), cy = y + 34;
            cv.fillCircle(cx, cy, 10, rgb(ACCENTS[i]));
            if (i == c.accent) cv.arc(cx, cy, 13.5f, 0, 360, 2, p.text);
            d.hit({cx - 16, cy - 16, 32, 32}, ACT_ACCENT, i);
        }
        y += 58;
        bool strip = st.taskbarSupported && c.mode == MODE_TASKBAR;
        d.slider(y, "Size", c.scale, 70, 180, "%", ACT_SCALE);
        if (!strip) { // the taskbar strip is transparent and square
            d.slider(y + 34, "Opacity", c.opacity, 30, 100, "%", ACT_OPACITY);
            d.slider(y + 68, "Corners", c.radius, 0, 28, "", ACT_RADIUS);
        }
        y += strip ? 40 : 108;
        d.toggle(y, "Show device names", strip ? c.taskbarNames : c.showNames, ACT_SHOW_NAMES);
        d.toggle(y + 36, "Show percentage", c.showPercent, ACT_SHOW_PERCENT);
        d.toggle(y + 72, "Color by battery level", c.levelColors, ACT_LEVEL_COLORS);
    } else if (st.tab == 1) {
        d.toggle(y, "Always on top", c.onTop, ACT_ON_TOP, "Off keeps the floating widget on the desktop");
        d.toggle(y + 48, "Lock position", c.locked, ACT_LOCKED);
        d.toggle(y + 86, "Start when I sign in", st.autostart, ACT_AUTOSTART);
        d.toggle(y + 124, "Show disconnected devices", c.showDisconnected, ACT_DISCONNECTED);
        float top = y + 162;
        if (st.taskbarSupported) { // PlayStation HID reading is Windows only; Linux gets it from the kernel
            d.toggle(top, "PlayStation controller battery", c.playstation, ACT_PLAYSTATION,
                     "Switches the pad to full reports until reconnected");
            top += 48;
        }
        d.toggle(top, "Low battery alerts", c.notifyLow, ACT_NOTIFY);
        y = top + 46;
        d.label("ALERT AT OR BELOW", y);
        const char* ln[] = {"10%", "15%", "20%", "30%"};
        const int lv[] = {10, 15, 20, 30};
        d.segmented(y + 21, ln, lv, 4, c.lowThreshold, ACT_THRESHOLD);
        y += 63;
        d.label("CHECK EVERY", y);
        const char* in[] = {"30 s", "1 min", "5 min", "15 min"};
        const int iv[] = {30, 60, 300, 900};
        d.segmented(y + 21, in, iv, 4, c.interval, ACT_INTERVAL);
    } else {
        int n = int(all.size());
        st.scroll = std::max(0, std::min(st.scroll, n - DEVICE_ROWS));
        if (n == 0) cv.text("No paired Bluetooth devices found.", {20, y + 20, PANEL_W - 40, 20}, 13, false, p.sub,
                            Align::Center);
        for (int i = st.scroll; i < n && i < st.scroll + DEVICE_ROWS; i++) {
            const Device& dev = all[i];
            Rect r{20, y, PANEL_W - 40, 48};
            cv.fillRoundRect(r, 10, p.card);
            cv.strokeRoundRect(r, 10, 1, p.border);
            drawDeviceIcon(cv, dev.kind, {r.x + 12, r.y + 12, 24, 24}, dev.connected ? p.accent : p.sub);
            cv.text(dev.name, {r.x + 48, r.y + 6, 226, 20}, 12.5f, true, p.text, Align::Left);
            std::string status = statusText(c, dev);
            if (dev.connected && dev.battery >= 0) status += " \xC2\xB7 " + percentText(dev);
            cv.text(status, {r.x + 48, r.y + 25, 226, 16}, 10.5f, false, p.sub, Align::Left);
            d.switchAt(r.x + r.w - 50, r.y + 13.5f, !c.hidden.count(dev.id));
            d.hit(r, ACT_DEVICE, i);
            y += 53;
        }
        if (n > DEVICE_ROWS) {
            d.button({20, 534, 80, 26}, "Up", false, ACT_SCROLL);
            st.hits.back().value = -1;
            d.button({PANEL_W - 100, 534, 80, 26}, "Down", false, ACT_SCROLL);
            st.hits.back().value = 1;
        }
        if (!st.deviceNote.empty())
            cv.text(st.deviceNote, {20, 562, PANEL_W - 40, 18}, 10.5f, false, p.sub, Align::Center);
    }

    // The label changes on every check, even when no battery level did.
    std::string refresh = "Refresh now";
    if (st.checking) refresh = "Checking\xE2\x80\xA6";
    else if (!st.checkedAt.empty()) refresh += " \xC2\xB7 " + st.checkedAt;
    d.button({20, PANEL_H - 52, 220, 34}, refresh.c_str(), true, ACT_REFRESH);
    d.button({248, PANEL_H - 52, PANEL_W - 268, 34}, "Quit", false, ACT_QUIT);
}

const Hit* hitTest(const PanelState& st, float x, float y) {
    for (const auto& h : st.hits)
        if (h.r.contains(x, y)) return &h;
    return nullptr;
}

int applyHit(PanelState& st, Config& c, const std::vector<Device>& all, const Hit& h, float x) {
    const int changed = FX_REDRAW | FX_SAVE | FX_WIDGET;
    auto sliderValue = [&] {
        float f = (x - (h.r.x + 8)) / (h.r.w - 16);
        f = std::max(0.0f, std::min(1.0f, f));
        return h.lo + int(std::lround(f * (h.hi - h.lo)));
    };
    auto setSlider = [&](int& field) {
        int v = sliderValue();
        if (v == field) return int(FX_NONE);
        field = v;
        return changed;
    };
    auto flip = [&](bool& b, int extra = 0) {
        b = !b;
        return changed | extra;
    };

    switch (h.action) {
    case ACT_CLOSE: return FX_CLOSE;
    case ACT_TAB: st.tab = h.value; return FX_REDRAW;
    case ACT_MODE: c.mode = h.value; return changed;
    case ACT_STYLE: c.style = h.value; return changed;
    case ACT_TASKBAR_SIDE:
        c.taskbarLeft = h.value;
        c.taskbarOffset = 0;
        return changed;
    case ACT_THEME: c.theme = h.value; return changed;
    case ACT_ACCENT: c.accent = h.value; return changed;
    case ACT_SCALE: return setSlider(c.scale);
    case ACT_OPACITY: return setSlider(c.opacity);
    case ACT_RADIUS: return setSlider(c.radius);
    case ACT_SHOW_NAMES: return flip(st.taskbarSupported && c.mode == MODE_TASKBAR ? c.taskbarNames : c.showNames);
    case ACT_SHOW_PERCENT: return flip(c.showPercent);
    case ACT_LEVEL_COLORS: return flip(c.levelColors);
    case ACT_ON_TOP: return flip(c.onTop);
    case ACT_LOCKED: return flip(c.locked);
    case ACT_NOTIFY: return flip(c.notifyLow);
    case ACT_AUTOSTART: st.autostart = !st.autostart; return FX_REDRAW | FX_AUTOSTART;
    case ACT_PLAYSTATION: return flip(c.playstation, FX_REFRESH);
    case ACT_DISCONNECTED: return flip(c.showDisconnected);
    case ACT_THRESHOLD: c.lowThreshold = h.value; return changed;
    case ACT_INTERVAL: c.interval = h.value; return FX_REDRAW | FX_SAVE | FX_TIMER;
    case ACT_DEVICE:
        if (h.value >= 0 && h.value < int(all.size())) {
            const std::string& id = all[h.value].id;
            if (!c.hidden.erase(id)) c.hidden.insert(id);
        }
        return changed;
    case ACT_SCROLL: st.scroll += h.value; return FX_REDRAW;
    case ACT_REFRESH: return FX_REFRESH;
    case ACT_QUIT: return FX_QUIT;
    default: return FX_NONE;
    }
}

} // namespace bb
