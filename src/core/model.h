// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// Shared data model: devices and user configuration. Strings are UTF-8.
#pragma once
#include <set>
#include <string>
#include <vector>

namespace bb {

enum class Kind { Generic, Headphones, Speaker, Mouse, Keyboard, Gamepad, Phone, Watch, Pen };

struct Device {
    std::string id;          // Bluetooth address, 12 upper-case hex digits
    std::string name;
    Kind kind = Kind::Generic;
    int battery = -1;        // percent, -1 = the device does not report it
    bool charging = false;
    bool connected = false;

    bool operator==(const Device& o) const {
        return id == o.id && name == o.name && kind == o.kind && battery == o.battery &&
               charging == o.charging && connected == o.connected;
    }
};

enum Mode { MODE_FLOATING = 0, MODE_TASKBAR = 1 };
enum Style { STYLE_LIST = 0, STYLE_RINGS = 1, STYLE_COMPACT = 2 };
enum Theme { THEME_AUTO = 0, THEME_DARK = 1, THEME_LIGHT = 2, THEME_BLACK = 3 };

const int POS_UNSET = -1000000;

struct Config {
    int mode = MODE_FLOATING;
    int style = STYLE_LIST;
    int theme = THEME_AUTO;
    int accent = 0;
    int scale = 100;         // percent
    int opacity = 92;        // background opacity, percent
    int radius = 16;
    int interval = 60;       // seconds between polls
    int lowThreshold = 20;
    int posX = POS_UNSET, posY = POS_UNSET;
    int taskbarLeft = 0;     // 0 = next to the tray, 1 = left edge
    int taskbarOffset = 0;   // drag adjustment, pixels
    bool showNames = true;
    bool taskbarNames = false; // the taskbar has little room, so off by default
    bool showPercent = true;
    bool levelColors = true;
    bool onTop = true;
    bool locked = false;
    bool showDisconnected = false;
    bool notifyLow = true;
    bool playstation = true; // read battery from PlayStation controllers (HID)
    bool visible = true;
    std::set<std::string> hidden;
};

Kind guessKind(const std::string& name, unsigned classOfDevice);

std::string serializeConfig(const Config& c);
void parseConfig(const std::string& text, Config& c);
bool loadConfigFile(const std::string& path, Config& c);

// Devices the widget should draw, honouring the hidden list and filters.
std::vector<Device> visibleDevices(const std::vector<Device>& all, const Config& c);
void sortDevices(std::vector<Device>& v);
std::vector<Device> demoDevices();

} // namespace bb
