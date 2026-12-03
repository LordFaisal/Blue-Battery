// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// Widget and settings panel, drawn once and shared by Windows and Linux.
#pragma once
#include <string>
#include <vector>

#include "canvas.h"
#include "model.h"

namespace bb {

struct Palette {
    bool dark;
    Color bg, card, text, sub, track, border, accent;
};

// systemDark is only consulted when the theme is "auto".
Palette makePalette(const Config& c, bool systemDark);
Color levelColor(const Palette& p, const Config& c, const Device& d);

struct Size {
    float w, h;
};

// Floating widget.
Size widgetSize(Canvas& measure, const Config& c, const std::vector<Device>& devices);
void drawWidget(Canvas& cv, const Config& c, const Palette& p, const std::vector<Device>& devices, Size size);

// Strip that sits on the taskbar; height is the taskbar height in logical units.
Size stripSize(Canvas& measure, const Config& c, const std::vector<Device>& devices, float height);
void drawStrip(Canvas& cv, const Config& c, const Palette& p, const std::vector<Device>& devices, Size size,
               bool hover);

void drawDeviceIcon(Canvas& cv, Kind kind, Rect box, Color color);

// ---------------------------------------------------------------- settings

const float PANEL_W = 380, PANEL_H = 640, PANEL_HEADER = 52;

enum Action {
    ACT_NONE = 0,
    ACT_CLOSE,
    ACT_TAB,
    ACT_MODE,
    ACT_STYLE,
    ACT_TASKBAR_SIDE,
    ACT_THEME,
    ACT_ACCENT,
    ACT_SCALE,
    ACT_OPACITY,
    ACT_RADIUS,
    ACT_SHOW_NAMES,
    ACT_SHOW_PERCENT,
    ACT_LEVEL_COLORS,
    ACT_ON_TOP,
    ACT_LOCKED,
    ACT_NOTIFY,
    ACT_AUTOSTART,
    ACT_PLAYSTATION,
    ACT_DISCONNECTED,
    ACT_THRESHOLD,
    ACT_INTERVAL,
    ACT_DEVICE,
    ACT_SCROLL,
    ACT_REFRESH,
    ACT_QUIT,
};

enum Effect {
    FX_NONE = 0,
    FX_REDRAW = 1,
    FX_SAVE = 2,
    FX_WIDGET = 4,    // widget needs a new layout
    FX_REFRESH = 8,   // poll devices again
    FX_TIMER = 16,    // polling interval changed
    FX_AUTOSTART = 32,
    FX_CLOSE = 64,
    FX_QUIT = 128,
};

struct Hit {
    Rect r;
    Action action;
    int value;
    bool slider;
    int lo, hi;
};

struct PanelState {
    int tab = 0;
    int scroll = 0;           // first device row shown
    bool checking = false;    // a device query is running
    std::string checkedAt;    // clock time of the last finished query
    bool autostart = false;
    bool taskbarSupported = false;
    std::string deviceNote;   // platform hint shown on the devices tab
    std::vector<Hit> hits;
};

void drawPanel(Canvas& cv, PanelState& st, const Config& c, const Palette& p, const std::vector<Device>& all);
const Hit* hitTest(const PanelState& st, float x, float y);
// x is only used by sliders.
int applyHit(PanelState& st, Config& c, const std::vector<Device>& all, const Hit& h, float x);

} // namespace bb
