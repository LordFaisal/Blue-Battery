// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// Blue Battery for Windows: a taskbar strip or floating widget, a tray icon and
// an on-demand settings panel. Idle cost is one timer; nothing is kept around
// between repaints except the pixels Windows holds for the layered windows.
#include "canvas_gdip.h"

#include <bluetoothapis.h>
#include <commctrl.h>
#include <dbt.h>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <cstdio>
#include <string>
#include <vector>

#include "../core/model.h"
#include "../core/ui.h"
#include "devices_win.h"
#include "util_win.h"

namespace {

using namespace bb;

const wchar_t* CLASS_CONTROL = L"BlueBattery.Control";
const wchar_t* CLASS_WIDGET = L"BlueBattery.Widget";
const wchar_t* CLASS_PANEL = L"BlueBattery.Panel";
const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const wchar_t* RUN_VALUE = L"BlueBattery";

const UINT MSG_TRAY = WM_APP + 1;
const UINT MSG_DEVICES = WM_APP + 2;
const UINT MSG_SETTINGS = WM_APP + 3;

const UINT_PTR TIMER_POLL = 1, TIMER_DEBOUNCE = 2, TIMER_DOCK = 3, TIMER_TRIM = 4;

enum MenuId { MENU_SETTINGS = 100, MENU_REFRESH, MENU_TOGGLE, MENU_FLOATING, MENU_TASKBAR, MENU_LOCK, MENU_QUIT };

struct App {
    HINSTANCE instance = nullptr;
    HWND control = nullptr, widget = nullptr, panel = nullptr, tooltip = nullptr;
    std::wstring summary; // one line per device, for the tray and strip tooltips
    Config config;
    PanelState panelState;
    std::vector<Device> devices;
    std::set<std::string> warned; // devices already alerted as low
    std::wstring configPath;
    bool demo = false;
    bool querying = false, queryAgain = false;
    bool hover = false, dragging = false, dragMoved = false;
    bool fullscreenHidden = false;
    POINT dragStart = {}, dragOrigin = {};
    const Hit* activeSlider = nullptr;
    Hit slider = {};
    float panelScale = 1;
    int panelX = 0, panelY = 0;
    UINT taskbarCreated = 0;
    NOTIFYICONDATAW tray = {};
    HICON trayIcon = nullptr;
    HDEVNOTIFY radioNotify = nullptr;
    HANDLE radio = nullptr;
} app;

// -------------------------------------------------------------- settings io

DWORD readDword(const wchar_t* key, const wchar_t* value, DWORD fallback) {
    DWORD data = 0, size = sizeof data;
    if (RegGetValueW(HKEY_CURRENT_USER, key, value, RRF_RT_REG_DWORD, nullptr, &data, &size) == ERROR_SUCCESS)
        return data;
    return fallback;
}

const wchar_t* PERSONALIZE = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
bool appsDark() { return readDword(PERSONALIZE, L"AppsUseLightTheme", 1) == 0; }
bool taskbarDark() { return readDword(PERSONALIZE, L"SystemUsesLightTheme", 0) == 0; }

void initConfigPath() {
    wchar_t base[MAX_PATH];
    if (FAILED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, base))) return;
    std::wstring dir = std::wstring(base) + L"\\BlueBattery";
    CreateDirectoryW(dir.c_str(), nullptr);
    app.configPath = dir + L"\\config.ini";
}

void loadConfig() {
    FILE* f = _wfopen(app.configPath.c_str(), L"rb");
    if (!f) return;
    std::string text;
    char buf[1024];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0 && text.size() < 65536) text.append(buf, n);
    fclose(f);
    parseConfig(text, app.config);
}

void saveConfig() {
    if (app.demo || app.configPath.empty()) return;
    std::wstring tmp = app.configPath + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return;
    std::string text = serializeConfig(app.config);
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    if (ok) MoveFileExW(tmp.c_str(), app.configPath.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::wstring autostartCommand() {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    return L"\"" + std::wstring(exe) + L"\"";
}

bool autostartEnabled() {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, RUN_VALUE, RRF_RT_REG_SZ, nullptr, nullptr, nullptr) ==
           ERROR_SUCCESS;
}

void setAutostart(bool on) {
    HKEY key;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (on) {
        std::wstring cmd = autostartCommand();
        RegSetValueExW(key, RUN_VALUE, 0, REG_SZ, reinterpret_cast<const BYTE*>(cmd.c_str()),
                       DWORD((cmd.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, RUN_VALUE);
    }
    RegCloseKey(key);
}

// --------------------------------------------------------------- rendering

float dpiScaleFor(HMONITOR monitor) {
    typedef HRESULT(WINAPI * Fn)(HMONITOR, int, UINT*, UINT*);
    static Fn fn = reinterpret_cast<Fn>(
        reinterpret_cast<void*>(GetProcAddress(LoadLibraryW(L"shcore.dll"), "GetDpiForMonitor")));
    UINT x = 96, y = 96;
    if (fn && fn(monitor, 0, &x, &y) == S_OK) return x / 96.0f;
    return 1.0f;
}

// Runs fn against a throwaway canvas, for text measurement.
template <class Fn> void withMeasure(Fn fn) {
    Gdiplus::Bitmap bitmap(1, 1, PixelFormat32bppPARGB);
    Gdiplus::Graphics graphics(&bitmap);
    GdipCanvas canvas(graphics);
    fn(canvas);
}

// Draws into a temporary premultiplied bitmap and hands it to the layered window.
template <class Fn> void present(HWND hwnd, int x, int y, int w, int h, float scale, Fn fn) {
    if (w <= 0 || h <= 0) return;
    BITMAPINFO info = {};
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = w;
    info.bmiHeader.biHeight = -h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP dib = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (dib) {
        HGDIOBJ old = SelectObject(mem, dib);
        {
            Gdiplus::Bitmap bitmap(w, h, w * 4, PixelFormat32bppPARGB, static_cast<BYTE*>(bits));
            Gdiplus::Graphics graphics(&bitmap);
            graphics.ScaleTransform(scale, scale);
            GdipCanvas canvas(graphics);
            fn(canvas);
        }
        POINT dst = {x, y}, src = {0, 0};
        SIZE size = {w, h};
        BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd, screen, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA);
        SelectObject(mem, old);
        DeleteObject(dib);
    }
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

int roundUp(float v) { return int(v + 0.999f); }

HWND taskbarWindow() { return FindWindowW(L"Shell_TrayWnd", nullptr); }

bool fullscreenAppOn(HMONITOR monitor) {
    HWND fg = GetForegroundWindow();
    if (!fg || fg == app.widget || fg == app.panel) return false;
    wchar_t cls[64] = L"";
    GetClassNameW(fg, cls, 64);
    if (!lstrcmpW(cls, L"Progman") || !lstrcmpW(cls, L"WorkerW") || !lstrcmpW(cls, L"Shell_TrayWnd") ||
        !lstrcmpW(cls, L"XamlExplorerHostIslandWindow"))
        return false;
    if (MonitorFromWindow(fg, MONITOR_DEFAULTTONULL) != monitor) return false;
    MONITORINFO mi = {sizeof mi};
    GetMonitorInfoW(monitor, &mi);
    RECT r;
    GetWindowRect(fg, &r);
    return r.left <= mi.rcMonitor.left && r.top <= mi.rcMonitor.top && r.right >= mi.rcMonitor.right &&
           r.bottom >= mi.rcMonitor.bottom;
}

struct StripPlace {
    bool ok = false;
    int x = 0, y = 0, w = 0, h = 0;
    float scale = 1;
};

StripPlace placeStrip(const std::vector<Device>& shown) {
    StripPlace place;
    HWND bar = taskbarWindow();
    RECT r;
    if (!bar || !GetWindowRect(bar, &r)) return place;
    int height = r.bottom - r.top, width = r.right - r.left;
    if (height <= 0 || height > width) return place; // vertical taskbars are not supported
    HMONITOR monitor = MonitorFromWindow(bar, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {sizeof mi};
    GetMonitorInfoW(monitor, &mi);
    // An auto-hidden taskbar slides off screen; follow it out of sight.
    int onScreen = min(r.bottom, mi.rcMonitor.bottom) - max(r.top, mi.rcMonitor.top);
    if (onScreen < height / 2 || fullscreenAppOn(monitor)) return place;

    float dpi = dpiScaleFor(monitor);
    float scale = dpi * app.config.scale / 100.0f;
    float logicalH = height / scale;
    if (logicalH < 28) {
        scale = height / 28.0f;
        logicalH = 28;
    }
    Size size = {};
    withMeasure([&](Canvas& cv) { size = stripSize(cv, app.config, shown, logicalH); });
    place.w = roundUp(size.w * scale);
    place.h = height;
    place.scale = scale;
    place.y = r.top;

    if (app.config.taskbarLeft) {
        place.x = r.left + int(8 * dpi) + app.config.taskbarOffset;
    } else {
        HWND tray = FindWindowExW(bar, nullptr, L"TrayNotifyWnd", nullptr);
        RECT t;
        int edge = r.right - int(220 * dpi);
        if (tray && GetWindowRect(tray, &t) && t.left > r.left) edge = t.left;
        place.x = edge - place.w - int(4 * dpi) + app.config.taskbarOffset;
    }
    place.x = max(int(r.left), min(place.x, int(r.right) - place.w));
    place.ok = true;
    return place;
}

void renderWidget() {
    if (!app.widget) return;
    if (!app.config.visible) {
        ShowWindow(app.widget, SW_HIDE);
        return;
    }
    std::vector<Device> shown = visibleDevices(app.devices, app.config);

    if (app.config.mode == MODE_TASKBAR) {
        StripPlace place = placeStrip(shown);
        app.fullscreenHidden = !place.ok;
        if (!place.ok) {
            ShowWindow(app.widget, SW_HIDE);
            return;
        }
        Config c = app.config;
        c.theme = THEME_AUTO; // text has to contrast with the real taskbar
        Palette palette = makePalette(c, taskbarDark());
        if (!palette.dark) palette.sub = rgb(0x44484F);
        Size size = {place.w / place.scale, place.h / place.scale};
        present(app.widget, place.x, place.y, place.w, place.h, place.scale,
                [&](Canvas& cv) { drawStrip(cv, c, palette, shown, size, app.hover); });
        ShowWindow(app.widget, SW_SHOWNOACTIVATE);
        SetWindowPos(app.widget, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }

    RECT current = {};
    GetWindowRect(app.widget, &current);
    POINT anchor = {app.config.posX, app.config.posY};
    HMONITOR monitor = app.config.posX == POS_UNSET ? MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY)
                                                    : MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof mi};
    GetMonitorInfoW(monitor, &mi);
    float scale = dpiScaleFor(monitor) * app.config.scale / 100.0f;
    Size size = {};
    withMeasure([&](Canvas& cv) { size = widgetSize(cv, app.config, shown); });
    int w = roundUp(size.w * scale), h = roundUp(size.h * scale);

    // posX/posY remember the top-right corner: the widget grows leftwards and
    // downwards, so a widget parked at the right edge stays there.
    int x, y;
    if (app.config.posX == POS_UNSET) {
        x = mi.rcWork.right - w - int(24 * scale);
        y = mi.rcWork.top + int(24 * scale);
    } else {
        x = app.config.posX - w;
        y = app.config.posY;
    }
    x = max(int(mi.rcWork.left), min(x, int(mi.rcWork.right) - w));
    y = max(int(mi.rcWork.top), min(y, int(mi.rcWork.bottom) - h));

    Palette palette = makePalette(app.config, appsDark());
    present(app.widget, x, y, w, h, scale, [&](Canvas& cv) { drawWidget(cv, app.config, palette, shown, size); });
    ShowWindow(app.widget, SW_SHOWNOACTIVATE);
    SetWindowPos(app.widget, app.config.onTop ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    if (!app.config.onTop) SetWindowPos(app.widget, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

LRESULT CALLBACK widgetProc(HWND, UINT, WPARAM, LPARAM);

TOOLINFOW toolInfo() {
    TOOLINFOW info = {};
    info.cbSize = sizeof info;
    info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
    info.hwnd = app.widget;
    info.uId = reinterpret_cast<UINT_PTR>(app.widget);
    info.lpszText = const_cast<wchar_t*>(app.summary.c_str());
    return info;
}

// Names are usually hidden on the taskbar, so hovering the strip shows them.
void createTooltip() {
    app.tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX, 0, 0,
                                  0, 0, app.widget, nullptr, app.instance, nullptr);
    if (!app.tooltip) return;
    SendMessageW(app.tooltip, TTM_SETMAXTIPWIDTH, 0, 480);
    TOOLINFOW info = toolInfo();
    SendMessageW(app.tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
}

// (Re)creates the widget window for the current mode.
void createWidget() {
    if (app.widget) {
        HWND old = app.widget;
        app.widget = nullptr;
        DestroyWindow(old);
    }
    bool strip = app.config.mode == MODE_TASKBAR;
    // Being owned by the taskbar keeps the strip above it, even after the
    // taskbar is clicked, without polling or injecting anything into Explorer.
    app.widget = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST, CLASS_WIDGET,
                                 L"Blue Battery", WS_POPUP, 0, 0, 10, 10, strip ? taskbarWindow() : nullptr, nullptr,
                                 app.instance, nullptr);
    app.hover = app.dragging = false;
    app.tooltip = nullptr; // owned by the previous widget and destroyed with it
    if (strip && app.widget) createTooltip();
    if (strip) SetTimer(app.control, TIMER_DOCK, 500, nullptr);
    else KillTimer(app.control, TIMER_DOCK);
    renderWidget();
}

// The strip only needs repainting when the taskbar moved under it.
void followTaskbar() {
    if (!app.widget || !IsWindow(app.widget)) {
        app.widget = nullptr;
        if (taskbarWindow()) createWidget();
        return;
    }
    if (!app.config.visible || app.dragging) return;
    StripPlace place = placeStrip(visibleDevices(app.devices, app.config));
    RECT r;
    GetWindowRect(app.widget, &r);
    bool shown = IsWindowVisible(app.widget) != 0;
    if (place.ok != shown || (place.ok && (r.left != place.x || r.top != place.y || r.right - r.left != place.w ||
                                           r.bottom - r.top != place.h)))
        renderWidget();
}

// ------------------------------------------------------------------- tray

HICON makeTrayIcon(int percent, Color color) {
    int size = GetSystemMetrics(SM_CXSMICON);
    if (size < 16) size = 16;
    Gdiplus::Bitmap bitmap(size, size, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics graphics(&bitmap);
        graphics.ScaleTransform(size / 16.0f, size / 16.0f);
        GdipCanvas cv(graphics);
        Color ink = taskbarDark() ? rgb(0xFFFFFF) : rgb(0x15181E);
        if (percent < 0) {
            drawDeviceIcon(cv, Kind::Generic, {0, 0, 16, 16}, ink);
        } else {
            cv.strokeRoundRect({3.5f, 2.5f, 9, 13}, 2, 1.2f, ink);
            cv.fillRoundRect({6, 0.5f, 4, 2}, 0.5f, ink);
            float h = 10.0f * percent / 100.0f;
            if (h < 1) h = 1;
            cv.fillRoundRect({5, 14 - h, 6, h}, 0.8f, color);
        }
    }
    HICON icon = nullptr;
    bitmap.GetHICON(&icon);
    return icon;
}

void updateTray(bool add = false) {
    std::vector<Device> shown = visibleDevices(app.devices, app.config);
    const Device* lowest = nullptr;
    std::wstring tip;
    for (const auto& d : shown) {
        if (!d.connected) continue;
        if (d.battery >= 0 && (!lowest || d.battery < lowest->battery)) lowest = &d;
        std::wstring line = widen(d.name);
        if (line.size() > 28) line = line.substr(0, 27) + L"\x2026";
        line += d.battery >= 0 ? L"  " + std::to_wstring(d.battery) + L"%" : L"  \x2014";
        if (tip.size() + line.size() + 1 < 127) tip += (tip.empty() ? L"" : L"\n") + line;
    }
    if (tip.empty()) tip = L"Blue Battery: no devices connected";
    app.summary = tip;
    if (app.tooltip) {
        TOOLINFOW info = toolInfo();
        SendMessageW(app.tooltip, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&info));
    }

    Palette palette = makePalette(app.config, taskbarDark());
    HICON icon = makeTrayIcon(lowest ? lowest->battery : -1,
                              lowest ? levelColor(palette, app.config, *lowest) : palette.sub);
    app.tray.cbSize = sizeof app.tray;
    app.tray.hWnd = app.control;
    app.tray.uID = 1;
    app.tray.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    app.tray.uCallbackMessage = MSG_TRAY;
    app.tray.hIcon = icon;
    lstrcpynW(app.tray.szTip, tip.c_str(), 128);
    if (add || !Shell_NotifyIconW(NIM_MODIFY, &app.tray)) Shell_NotifyIconW(NIM_ADD, &app.tray);
    if (app.trayIcon) DestroyIcon(app.trayIcon);
    app.trayIcon = icon;
}

void alertLowBatteries() {
    for (const auto& d : app.devices) {
        bool low = d.connected && d.battery >= 0 && d.battery <= app.config.lowThreshold && !d.charging;
        if (!low) {
            if (d.charging || d.battery > app.config.lowThreshold + 5) app.warned.erase(d.id);
            continue;
        }
        if (!app.config.notifyLow || app.config.hidden.count(d.id) || !app.warned.insert(d.id).second) continue;
        NOTIFYICONDATAW n = app.tray;
        n.uFlags = NIF_INFO;
        n.dwInfoFlags = NIIF_WARNING;
        lstrcpynW(n.szInfoTitle, L"Low battery", 64);
        std::wstring text = widen(d.name) + L" is at " + std::to_wstring(d.battery) + L"%";
        lstrcpynW(n.szInfo, text.c_str(), 256);
        Shell_NotifyIconW(NIM_MODIFY, &n);
    }
}

// ---------------------------------------------------------------- polling

struct Query {
    HWND target;
    bool playstation;
};

DWORD WINAPI queryThread(void* param) {
    Query* q = static_cast<Query*>(param);
    auto* result = new std::vector<Device>(queryDevices(q->playstation));
    if (!PostMessageW(q->target, MSG_DEVICES, 0, reinterpret_cast<LPARAM>(result))) delete result;
    delete q;
    return 0;
}

void renderPanel();

void refresh() {
    if (app.demo) return;
    if (app.querying) {
        app.queryAgain = true;
        return;
    }
    Query* q = new Query{app.control, app.config.playstation};
    HANDLE t = CreateThread(nullptr, 256 * 1024, queryThread, q, STACK_SIZE_PARAM_IS_A_RESERVATION, nullptr);
    if (!t) {
        delete q;
        return;
    }
    app.querying = true;
    CloseHandle(t);
    app.panelState.checking = true;
    renderPanel();
}

void markChecked() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char text[16];
    snprintf(text, sizeof text, "%02d:%02d:%02d", t.wHour, t.wMinute, t.wSecond);
    app.panelState.checking = false;
    app.panelState.checkedAt = text;
}

void startPollTimer() { SetTimer(app.control, TIMER_POLL, app.config.interval * 1000, nullptr); }

void trimMemory() { SetProcessWorkingSetSize(GetCurrentProcess(), SIZE_T(-1), SIZE_T(-1)); }

// Connect / disconnect events from the Bluetooth radio, so changes show at once.
void unwatchRadio() {
    if (app.radioNotify) UnregisterDeviceNotification(app.radioNotify);
    if (app.radio) CloseHandle(app.radio);
    app.radioNotify = nullptr;
    app.radio = nullptr;
}

void watchRadio() {
    unwatchRadio();
    BLUETOOTH_FIND_RADIO_PARAMS params = {sizeof params};
    HBLUETOOTH_RADIO_FIND find = BluetoothFindFirstRadio(&params, &app.radio);
    if (!find) {
        app.radio = nullptr;
        return;
    }
    BluetoothFindRadioClose(find);
    DEV_BROADCAST_HANDLE filter = {};
    filter.dbch_size = sizeof filter;
    filter.dbch_devicetype = DBT_DEVTYP_HANDLE;
    filter.dbch_handle = app.radio;
    app.radioNotify = RegisterDeviceNotificationW(app.control, &filter, DEVICE_NOTIFY_WINDOW_HANDLE);
}

// ----------------------------------------------------------------- panel

void renderPanel() {
    if (!app.panel) return;
    Palette palette = makePalette(app.config, appsDark());
    present(app.panel, app.panelX, app.panelY, roundUp(PANEL_W * app.panelScale), roundUp(PANEL_H * app.panelScale),
            app.panelScale, [&](Canvas& cv) { drawPanel(cv, app.panelState, app.config, palette, app.devices); });
}

void openPanel() {
    if (app.panel) {
        SetForegroundWindow(app.panel);
        return;
    }
    POINT cursor;
    GetCursorPos(&cursor);
    HMONITOR monitor = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi = {sizeof mi};
    GetMonitorInfoW(monitor, &mi);
    int workW = mi.rcWork.right - mi.rcWork.left, workH = mi.rcWork.bottom - mi.rcWork.top;
    app.panelScale = min(dpiScaleFor(monitor), (workH - 16) / PANEL_H);
    int w = roundUp(PANEL_W * app.panelScale), h = roundUp(PANEL_H * app.panelScale);
    app.panelX = mi.rcWork.left + (workW - w) / 2;
    app.panelY = mi.rcWork.top + (workH - h) / 2;
    app.panelState.autostart = autostartEnabled();
    app.panelState.taskbarSupported = true;
    app.panelState.deviceNote = "Pair new devices in Windows Bluetooth settings.";
    app.panel = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_APPWINDOW, CLASS_PANEL, L"Blue Battery settings",
                                WS_POPUP, app.panelX, app.panelY, w, h, nullptr, nullptr, app.instance, nullptr);
    renderPanel();
    ShowWindow(app.panel, SW_SHOW);
    SetForegroundWindow(app.panel);
    refresh();
}

void applyEffects(int fx) {
    if (fx & FX_QUIT) {
        DestroyWindow(app.control);
        return;
    }
    if (fx & FX_CLOSE) {
        DestroyWindow(app.panel);
        return;
    }
    if (fx & FX_AUTOSTART) setAutostart(app.panelState.autostart);
    if (fx & FX_TIMER) startPollTimer();
    if (fx & FX_WIDGET) {
        bool strip = app.config.mode == MODE_TASKBAR;
        bool owned = app.widget && GetWindow(app.widget, GW_OWNER) != nullptr;
        if (strip != owned) createWidget();
        else renderWidget();
        updateTray();
    }
    if (fx & FX_REFRESH) refresh();
    if (fx & FX_REDRAW) renderPanel();
}

// Sliders save on release, everything else immediately.
void panelHit(const Hit& hit, float x) {
    int fx = applyHit(app.panelState, app.config, app.devices, hit, x);
    if ((fx & FX_SAVE) && !hit.slider) saveConfig();
    applyEffects(fx);
}

LRESULT CALLBACK panelProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    float x = GET_X_LPARAM(lp) / app.panelScale, y = GET_Y_LPARAM(lp) / app.panelScale;
    switch (msg) {
    case WM_LBUTTONDOWN: {
        const Hit* hit = hitTest(app.panelState, x, y);
        if (hit) {
            Hit copy = *hit; // redrawing rebuilds the list
            if (copy.slider) {
                SetCapture(hwnd);
                panelHit(copy, x);
                app.slider = copy;
                app.activeSlider = &app.slider;
            } else {
                panelHit(copy, x);
            }
        } else if (y < PANEL_HEADER) {
            ReleaseCapture();
            SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (app.activeSlider && (wp & MK_LBUTTON)) {
            Hit copy = app.slider;
            panelHit(copy, x);
            app.activeSlider = &app.slider;
        }
        return 0;
    case WM_LBUTTONUP:
        if (app.activeSlider) {
            app.activeSlider = nullptr;
            ReleaseCapture();
            saveConfig();
        }
        return 0;
    case WM_MOVE:
        app.panelX = GET_X_LPARAM(lp);
        app.panelY = GET_Y_LPARAM(lp);
        return 0;
    case WM_MOUSEWHEEL:
        if (app.panelState.tab == 2) {
            app.panelState.scroll += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? -1 : 1;
            renderPanel();
        }
        return 0;
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) DestroyWindow(hwnd);
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return TRUE;
    case WM_DESTROY:
        app.panel = nullptr;
        app.activeSlider = nullptr;
        std::vector<Hit>().swap(app.panelState.hits);
        saveConfig();
        SetTimer(app.control, TIMER_TRIM, 1500, nullptr);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void showMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, MENU_SETTINGS, L"Settings\x2026");
    AppendMenuW(menu, MF_STRING, MENU_REFRESH, L"Refresh now");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (app.config.mode == MODE_FLOATING ? MF_CHECKED : 0), MENU_FLOATING,
                L"Floating widget");
    AppendMenuW(menu, MF_STRING | (app.config.mode == MODE_TASKBAR ? MF_CHECKED : 0), MENU_TASKBAR, L"On the taskbar");
    AppendMenuW(menu, MF_STRING | (app.config.locked ? MF_CHECKED : 0), MENU_LOCK, L"Lock position");
    AppendMenuW(menu, MF_STRING, MENU_TOGGLE, app.config.visible ? L"Hide widget" : L"Show widget");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, MENU_QUIT, L"Quit");
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(app.control);
    int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, p.x, p.y, 0, app.control, nullptr);
    DestroyMenu(menu);
    PostMessageW(app.control, WM_NULL, 0, 0);
    switch (id) {
    case MENU_SETTINGS: openPanel(); return;
    case MENU_REFRESH: refresh(); return;
    case MENU_FLOATING: app.config.mode = MODE_FLOATING; app.config.visible = true; break;
    case MENU_TASKBAR: app.config.mode = MODE_TASKBAR; app.config.visible = true; break;
    case MENU_LOCK: app.config.locked = !app.config.locked; break;
    case MENU_TOGGLE: app.config.visible = !app.config.visible; break;
    case MENU_QUIT: DestroyWindow(app.control); return;
    default: return;
    }
    saveConfig();
    applyEffects(FX_WIDGET | FX_REDRAW);
}

LRESULT CALLBACK widgetProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    bool strip = app.config.mode == MODE_TASKBAR;
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_LBUTTONDOWN: {
        app.dragging = true;
        app.dragMoved = false;
        GetCursorPos(&app.dragStart);
        RECT r;
        GetWindowRect(hwnd, &r);
        app.dragOrigin = {r.left, r.top};
        SetCapture(hwnd);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (strip && !app.hover) {
            app.hover = true;
            TRACKMOUSEEVENT track = {sizeof track, TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            renderWidget();
        }
        if (!app.dragging || app.config.locked) return 0;
        POINT p;
        GetCursorPos(&p);
        int dx = p.x - app.dragStart.x, dy = p.y - app.dragStart.y;
        if (!app.dragMoved && abs(dx) < GetSystemMetrics(SM_CXDRAG) && abs(dy) < GetSystemMetrics(SM_CYDRAG)) return 0;
        app.dragMoved = true;
        SetWindowPos(hwnd, nullptr, app.dragOrigin.x + dx, strip ? app.dragOrigin.y : app.dragOrigin.y + dy, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_MOUSELEAVE:
        app.hover = false;
        renderWidget();
        return 0;
    case WM_LBUTTONUP:
        if (app.dragging) {
            app.dragging = false;
            ReleaseCapture();
            if (app.dragMoved) {
                RECT r;
                GetWindowRect(hwnd, &r);
                if (strip) {
                    app.config.taskbarOffset += r.left - app.dragOrigin.x;
                } else {
                    app.config.posX = r.right;
                    app.config.posY = r.top;
                }
                saveConfig();
                renderWidget();
            } else if (strip) {
                openPanel();
            }
        }
        return 0;
    case WM_CAPTURECHANGED: app.dragging = false; return 0;
    case WM_LBUTTONDBLCLK: openPanel(); return 0;
    case WM_RBUTTONUP: showMenu(); return 0;
    case WM_DESTROY:
        // Explorer destroying the taskbar takes the strip with it.
        if (app.widget == hwnd) app.widget = nullptr;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK controlProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == app.taskbarCreated && msg) {
        updateTray(true);
        createWidget();
        return 0;
    }
    switch (msg) {
    case MSG_DEVICES: {
        auto* result = reinterpret_cast<std::vector<Device>*>(lp);
        app.querying = false;
        markChecked();
        if (*result != app.devices) {
            app.devices.swap(*result);
            renderWidget();
            updateTray();
        }
        renderPanel();
        delete result;
        alertLowBatteries();
        if (app.queryAgain) {
            app.queryAgain = false;
            refresh();
        }
        return 0;
    }
    case MSG_SETTINGS: openPanel(); return 0;
    case MSG_TRAY:
        switch (LOWORD(lp)) {
        case WM_LBUTTONUP: openPanel(); break;
        case WM_RBUTTONUP: showMenu(); break;
        case WM_MBUTTONUP:
            app.config.visible = !app.config.visible;
            saveConfig();
            renderWidget();
            break;
        }
        return 0;
    case WM_TIMER:
        if (wp == TIMER_POLL) refresh();
        else if (wp == TIMER_DOCK) followTaskbar();
        else if (wp == TIMER_DEBOUNCE) {
            KillTimer(hwnd, TIMER_DEBOUNCE);
            refresh();
        } else if (wp == TIMER_TRIM) {
            KillTimer(hwnd, TIMER_TRIM);
            trimMemory();
        }
        return 0;
    case WM_DEVICECHANGE: {
        auto* header = reinterpret_cast<DEV_BROADCAST_HDR*>(lp);
        if ((wp == DBT_DEVICEQUERYREMOVE || wp == DBT_DEVICEREMOVECOMPLETE) && header &&
            header->dbch_devicetype == DBT_DEVTYP_HANDLE)
            unwatchRadio(); // holding it open would block disabling the adapter
        else if (wp == DBT_DEVNODES_CHANGED && !app.radio)
            watchRadio();
        // Several events arrive per change, and battery data lags a moment.
        SetTimer(hwnd, TIMER_DEBOUNCE, 2500, nullptr);
        return TRUE;
    }
    case WM_POWERBROADCAST:
        if (wp == PBT_APMRESUMEAUTOMATIC) {
            watchRadio();
            SetTimer(hwnd, TIMER_DEBOUNCE, 4000, nullptr);
        }
        return TRUE;
    case WM_SETTINGCHANGE:
    case WM_DISPLAYCHANGE:
        renderWidget();
        updateTray();
        renderPanel();
        return 0;
    case WM_CLOSE: DestroyWindow(hwnd); return 0;
    case WM_DESTROY:
        if (app.panel) DestroyWindow(app.panel);
        if (app.widget) DestroyWindow(app.widget);
        Shell_NotifyIconW(NIM_DELETE, &app.tray);
        unwatchRadio();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void registerClass(const wchar_t* name, WNDPROC proc, UINT style) {
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof wc;
    wc.style = style;
    wc.lpfnWndProc = proc;
    wc.hInstance = app.instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = name;
    RegisterClassExW(&wc);
}

// ------------------------------------------------------------ command line

void printDevices() {
    std::string out;
    for (const auto& d : queryDevices(app.config.playstation)) {
        char line[512];
        snprintf(line, sizeof line, "%s\t%s\t%s\t%d%s\n", d.id.c_str(), d.name.c_str(),
                 d.connected ? "connected" : "disconnected", d.battery, d.charging ? "\tcharging" : "");
        out += line;
    }
    DWORD written;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), out.data(), DWORD(out.size()), &written, nullptr);
}

bool savePng(Gdiplus::Bitmap& bitmap, const std::wstring& path) {
    const CLSID png = {0x557CF406, 0x1A04, 0x11D3, {0x9A, 0x73, 0x00, 0x00, 0xF8, 0x1E, 0xF3, 0x2E}};
    return bitmap.Save(path.c_str(), &png, nullptr) == Gdiplus::Ok;
}

template <class Fn> void renderPng(const std::wstring& path, Size size, Fn fn) {
    const float scale = 2;
    Gdiplus::Bitmap bitmap(roundUp(size.w * scale), roundUp(size.h * scale), PixelFormat32bppPARGB);
    {
        Gdiplus::Graphics graphics(&bitmap);
        graphics.ScaleTransform(scale, scale);
        GdipCanvas cv(graphics);
        fn(cv);
    }
    savePng(bitmap, path);
}

// Writes screenshots of every view with sample devices (used for the docs).
void renderSamples(const std::wstring& dir) {
    CreateDirectoryW(dir.c_str(), nullptr);
    std::vector<Device> devices = demoDevices();
    const wchar_t* styles[] = {L"list", L"rings", L"compact"};
    for (int theme = THEME_DARK; theme <= THEME_LIGHT; theme++) {
        std::wstring suffix = theme == THEME_DARK ? L"-dark.png" : L"-light.png";
        Config c;
        c.theme = theme;
        c.opacity = 100;
        Palette p = makePalette(c, true);
        for (int s = 0; s < 3; s++) {
            c.style = s;
            Size size = {};
            withMeasure([&](Canvas& cv) { size = widgetSize(cv, c, devices); });
            renderPng(dir + L"\\" + styles[s] + suffix, size,
                      [&](Canvas& cv) { drawWidget(cv, c, p, devices, size); });
        }
        c.showNames = false;
        Size strip = {};
        withMeasure([&](Canvas& cv) { strip = stripSize(cv, c, devices, 48); });
        renderPng(dir + L"\\taskbar" + suffix, strip, [&](Canvas& cv) {
            cv.fillRoundRect({0, 0, strip.w, strip.h}, 0, p.bg);
            drawStrip(cv, c, p, devices, strip, false);
        });
        c.showNames = true;
        const wchar_t* tabs[] = {L"appearance", L"behavior", L"devices"};
        for (int tab = 0; tab < 3; tab++) {
            PanelState st;
            st.tab = tab;
            st.taskbarSupported = true;
            renderPng(dir + L"\\settings-" + tabs[tab] + suffix, {PANEL_W, PANEL_H},
                      [&](Canvas& cv) { drawPanel(cv, st, c, p, devices); });
        }
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    app.instance = instance;
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool list = false, settings = false, quit = false;
    std::wstring renderDir;
    for (int i = 1; i < argc; i++) {
        if (!lstrcmpW(argv[i], L"--demo")) app.demo = true;
        else if (!lstrcmpW(argv[i], L"--list")) list = true;
        else if (!lstrcmpW(argv[i], L"--settings")) settings = true;
        else if (!lstrcmpW(argv[i], L"--quit")) quit = true;
        else if (!lstrcmpW(argv[i], L"--render") && i + 1 < argc) renderDir = argv[++i];
    }
    LocalFree(argv);

    initConfigPath();
    app.config.mode = MODE_TASKBAR; // Windows default; the saved setting wins
    loadConfig();
    if (list) {
        printDevices();
        return 0;
    }

    HANDLE mutex = nullptr;
    if (renderDir.empty()) {
        mutex = CreateMutexW(nullptr, TRUE, L"Local\\BlueBattery.Instance");
        bool running = GetLastError() == ERROR_ALREADY_EXISTS;
        if (running || quit) {
            // A second launch opens the running instance's settings.
            HWND other = FindWindowW(CLASS_CONTROL, nullptr);
            if (other) PostMessageW(other, quit ? WM_CLOSE : MSG_SETTINGS, 0, 0);
            return 0;
        }
    }

    ULONG_PTR gdiplus = 0;
    Gdiplus::GdiplusStartupInput input;
    input.SuppressBackgroundThread = FALSE;
    Gdiplus::GdiplusStartup(&gdiplus, &input, nullptr);

    if (!renderDir.empty()) {
        renderSamples(renderDir);
        Gdiplus::GdiplusShutdown(gdiplus);
        return 0;
    }

    INITCOMMONCONTROLSEX controls = {sizeof controls, ICC_WIN95_CLASSES};
    InitCommonControlsEx(&controls);
    registerClass(CLASS_CONTROL, controlProc, 0);
    registerClass(CLASS_WIDGET, widgetProc, CS_DBLCLKS);
    registerClass(CLASS_PANEL, panelProc, 0);
    app.taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    // A hidden top-level window (not message-only) so broadcasts reach it.
    app.control = CreateWindowExW(WS_EX_TOOLWINDOW, CLASS_CONTROL, L"Blue Battery", WS_POPUP, 0, 0, 0, 0, nullptr,
                                  nullptr, instance, nullptr);

    // Ask Windows to schedule us on efficiency cores.
    PROCESS_POWER_THROTTLING_STATE throttle = {};
    throttle.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    throttle.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    throttle.StateMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttle, sizeof throttle);

    if (app.demo) app.devices = demoDevices();
    updateTray(true);
    createWidget();
    watchRadio();
    startPollTimer();
    refresh();
    if (settings) openPanel();
    SetTimer(app.control, TIMER_TRIM, 5000, nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (app.trayIcon) DestroyIcon(app.trayIcon);
    Gdiplus::GdiplusShutdown(gdiplus);
    if (mutex) CloseHandle(mutex);
    return 0;
}
