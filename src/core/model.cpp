// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
#include "model.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace bb {

static bool has(const std::string& s, const char* sub) { return s.find(sub) != std::string::npos; }

Kind guessKind(const std::string& name, unsigned cod) {
    std::string n = name;
    for (char& ch : n)
        if (ch >= 'A' && ch <= 'Z') ch += 32;

    // The name is usually more precise than the Bluetooth device class.
    if (has(n, "controller") || has(n, "gamepad") || has(n, "dualsense") || has(n, "dualshock") || has(n, "joy-con"))
        return Kind::Gamepad;
    if (has(n, "keyboard") || has(n, "keys") || has(n, "keychron")) return Kind::Keyboard;
    if (has(n, "mouse") || has(n, "mx master") || has(n, "mx anywhere") || has(n, "trackpad")) return Kind::Mouse;
    if (has(n, "buds") || has(n, "airpods") || has(n, "headphone") || has(n, "headset") || has(n, "wh-1000") ||
        has(n, "wf-1000") || has(n, "earphone"))
        return Kind::Headphones;
    if (has(n, "speaker") || has(n, "soundbar") || has(n, "boom") || has(n, "jbl flip")) return Kind::Speaker;
    if (has(n, "watch") || has(n, "band")) return Kind::Watch;
    if (has(n, "pencil") || has(n, " pen")) return Kind::Pen;
    if (has(n, "phone") || has(n, "galaxy s") || has(n, "pixel")) return Kind::Phone;

    unsigned major = (cod >> 8) & 0x1F, minor = (cod >> 2) & 0x3F;
    if (major == 2) return Kind::Phone;
    if (major == 4) return (minor == 5 || minor == 10) ? Kind::Speaker : Kind::Headphones;
    if (major == 5) {
        if (minor & 0x10) return Kind::Keyboard;
        if (minor & 0x20) return Kind::Mouse;
        if ((minor & 0x0F) == 1 || (minor & 0x0F) == 2) return Kind::Gamepad;
    }
    if (major == 7) return Kind::Watch;
    return Kind::Generic;
}

std::string serializeConfig(const Config& c) {
    std::string s;
    auto put = [&](const char* k, int v) {
        char line[96];
        snprintf(line, sizeof line, "%s=%d\n", k, v);
        s += line;
    };
    put("mode", c.mode);
    put("style", c.style);
    put("theme", c.theme);
    put("accent", c.accent);
    put("scale", c.scale);
    put("opacity", c.opacity);
    put("radius", c.radius);
    put("interval", c.interval);
    put("low_threshold", c.lowThreshold);
    put("pos_x", c.posX);
    put("pos_y", c.posY);
    put("taskbar_left", c.taskbarLeft);
    put("taskbar_offset", c.taskbarOffset);
    put("show_names", c.showNames);
    put("taskbar_names", c.taskbarNames);
    put("show_percent", c.showPercent);
    put("level_colors", c.levelColors);
    put("on_top", c.onTop);
    put("locked", c.locked);
    put("show_disconnected", c.showDisconnected);
    put("notify_low", c.notifyLow);
    put("playstation", c.playstation);
    put("visible", c.visible);
    for (const auto& id : c.hidden) s += "hidden=" + id + "\n";
    return s;
}

void parseConfig(const std::string& text, Config& c) {
    c.hidden.clear();
    size_t pos = 0;
    while (pos < text.size()) {
        size_t end = text.find('\n', pos);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(pos, end - pos);
        pos = end + 1;
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        size_t eq = line.find('=');
        if (eq == std::string::npos || line[0] == '#') continue;
        std::string k = line.substr(0, eq), val = line.substr(eq + 1);
        if (k == "hidden") {
            if (!val.empty()) c.hidden.insert(val);
            continue;
        }
        int v = atoi(val.c_str());
        auto clamp = [v](int lo, int hi) { return std::max(lo, std::min(hi, v)); };
        if (k == "mode") c.mode = clamp(0, 1);
        else if (k == "style") c.style = clamp(0, 2);
        else if (k == "theme") c.theme = clamp(0, 3);
        else if (k == "accent") c.accent = clamp(0, 7);
        else if (k == "scale") c.scale = clamp(70, 180);
        else if (k == "opacity") c.opacity = clamp(30, 100);
        else if (k == "radius") c.radius = clamp(0, 28);
        else if (k == "interval") c.interval = clamp(10, 3600);
        else if (k == "low_threshold") c.lowThreshold = clamp(5, 50);
        else if (k == "pos_x") c.posX = v;
        else if (k == "pos_y") c.posY = v;
        else if (k == "taskbar_left") c.taskbarLeft = clamp(0, 1);
        else if (k == "taskbar_offset") c.taskbarOffset = clamp(-10000, 10000);
        else if (k == "show_names") c.showNames = v != 0;
        else if (k == "taskbar_names") c.taskbarNames = v != 0;
        else if (k == "show_percent") c.showPercent = v != 0;
        else if (k == "level_colors") c.levelColors = v != 0;
        else if (k == "on_top") c.onTop = v != 0;
        else if (k == "locked") c.locked = v != 0;
        else if (k == "show_disconnected") c.showDisconnected = v != 0;
        else if (k == "notify_low") c.notifyLow = v != 0;
        else if (k == "playstation") c.playstation = v != 0;
        else if (k == "visible") c.visible = v != 0;
    }
}

bool loadConfigFile(const std::string& path, Config& c) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::string text;
    char buf[1024];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && text.size() < 65536) text.append(buf, n);
    fclose(f);
    parseConfig(text, c);
    return true;
}

std::vector<Device> visibleDevices(const std::vector<Device>& all, const Config& c) {
    std::vector<Device> out;
    for (const auto& d : all) {
        if (c.hidden.count(d.id)) continue;
        if (!d.connected && !c.showDisconnected) continue;
        out.push_back(d);
    }
    return out;
}

void sortDevices(std::vector<Device>& v) {
    std::sort(v.begin(), v.end(), [](const Device& a, const Device& b) {
        if (a.connected != b.connected) return a.connected;
        if (a.name != b.name) return a.name < b.name;
        return a.id < b.id;
    });
}

std::vector<Device> demoDevices() {
    return {
        {"AA0000000001", "WH-1000XM5", Kind::Headphones, 82, false, true},
        {"AA0000000002", "MX Master 3S", Kind::Mouse, 46, false, true},
        {"AA0000000003", "DualSense Wireless Controller", Kind::Gamepad, 65, true, true},
        {"AA0000000004", "Keychron K3", Kind::Keyboard, 14, false, true},
    };
}

} // namespace bb
