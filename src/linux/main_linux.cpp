// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// Blue Battery for Linux: plain Xlib + Cairo + libdbus, no toolkit. Runs on X11
// and, through XWayland, on Wayland desktops. The process sleeps in poll() until
// BlueZ, the X server or the refresh deadline wakes it.
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xresource.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <cairo/cairo.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../core/model.h"
#include "../core/ui.h"
#include "devices_linux.h"

namespace {

using namespace bb;

// ----------------------------------------------------------------- canvas

class CairoCanvas : public Canvas {
public:
    explicit CairoCanvas(cairo_t* context) : cr(context) {}

    void fillRoundRect(Rect r, float radius, Color c) override {
        path(r, radius);
        color(c);
        cairo_fill(cr);
    }
    void strokeRoundRect(Rect r, float radius, float width, Color c) override {
        path(r, radius);
        color(c);
        cairo_set_line_width(cr, width);
        cairo_stroke(cr);
    }
    void fillCircle(float cx, float cy, float radius, Color c) override {
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, radius, 0, 2 * M_PI);
        color(c);
        cairo_fill(cr);
    }
    void arc(float cx, float cy, float radius, float start, float sweep, float width, Color c) override {
        cairo_new_path(cr);
        cairo_arc(cr, cx, cy, radius, start * M_PI / 180, (start + sweep) * M_PI / 180);
        color(c);
        cairo_set_line_width(cr, width);
        cairo_set_line_cap(cr, sweep < 359.9f ? CAIRO_LINE_CAP_ROUND : CAIRO_LINE_CAP_BUTT);
        cairo_stroke(cr);
    }
    void polyline(const Point* p, int count, float width, Color c) override {
        trace(p, count);
        color(c);
        cairo_set_line_width(cr, width);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        cairo_stroke(cr);
    }
    void fillPolygon(const Point* p, int count, Color c) override {
        trace(p, count);
        cairo_close_path(cr);
        color(c);
        cairo_fill(cr);
    }
    void text(const std::string& s, Rect r, float size, bool bold, Color c, Align align) override {
        font(size, bold);
        std::string t = s;
        if (advance(t) > r.w) {
            std::string cut = s;
            do {
                // drop one whole UTF-8 character
                while (!cut.empty() && (static_cast<unsigned char>(cut.back()) & 0xC0) == 0x80) cut.pop_back();
                if (!cut.empty()) cut.pop_back();
                t = cut + "\xE2\x80\xA6";
            } while (!cut.empty() && advance(t) > r.w);
        }
        float w = advance(t), x = r.x;
        if (align == Align::Center) x += (r.w - w) / 2;
        else if (align == Align::Right) x += r.w - w;
        cairo_font_extents_t fe;
        cairo_font_extents(cr, &fe);
        color(c);
        cairo_move_to(cr, x, r.y + (r.h + fe.ascent - fe.descent) / 2);
        cairo_show_text(cr, t.c_str());
    }
    float textWidth(const std::string& s, float size, bool bold) override {
        font(size, bold);
        return advance(s) + 1.5f;
    }

private:
    cairo_t* cr;

    void color(Color c) { cairo_set_source_rgba(cr, c.r / 255.0, c.g / 255.0, c.b / 255.0, c.a / 255.0); }
    void font(float size, bool bold) {
        cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL,
                               bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(cr, size);
    }
    float advance(const std::string& s) {
        cairo_text_extents_t e;
        cairo_text_extents(cr, s.c_str(), &e);
        return float(e.x_advance);
    }
    void trace(const Point* p, int count) {
        cairo_new_path(cr);
        cairo_move_to(cr, p[0].x, p[0].y);
        for (int i = 1; i < count; i++) cairo_line_to(cr, p[i].x, p[i].y);
    }
    void path(Rect r, float radius) {
        cairo_new_path(cr);
        float k = std::min(radius, std::min(r.w, r.h) / 2);
        if (k <= 0.1f) {
            cairo_rectangle(cr, r.x, r.y, r.w, r.h);
            return;
        }
        cairo_arc(cr, r.x + r.w - k, r.y + k, k, -M_PI / 2, 0);
        cairo_arc(cr, r.x + r.w - k, r.y + r.h - k, k, 0, M_PI / 2);
        cairo_arc(cr, r.x + k, r.y + r.h - k, k, M_PI / 2, M_PI);
        cairo_arc(cr, r.x + k, r.y + k, k, M_PI, 3 * M_PI / 2);
        cairo_close_path(cr);
    }
};

// ------------------------------------------------------------------ state

struct Window_ {
    Window id = 0;
    int x = 0, y = 0, w = 0, h = 0;
    float scale = 1;
};

struct App {
    Display* display = nullptr;
    int screen = 0;
    Window root = 0;
    Visual* visual = nullptr;
    int depth = 0;
    Colormap colormap = 0;
    float dpiScale = 1;
    Window_ widget, panel;
    Config config;
    PanelState panelState;
    std::vector<Device> devices;
    std::set<std::string> warned;
    std::string configDir, configPath, autostartPath;
    DBusConnection* systemBus = nullptr;
    DBusConnection* sessionBus = nullptr;
    bool demo = false, running = true;
    bool dragging = false, dragMoved = false;
    int dragRootX = 0, dragRootY = 0, dragWinX = 0, dragWinY = 0;
    Window dragWindow = 0;
    Time lastClick = 0;
    bool sliding = false;
    Hit slider = {};
    long long nextPoll = 0, debounce = 0;
} app;

volatile sig_atomic_t stopRequested = 0;
void onSignal(int) { stopRequested = 1; }

long long nowMs() {
    timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

void initPaths() {
    const char* xdg = getenv("XDG_CONFIG_HOME");
    const char* home = getenv("HOME");
    std::string base = xdg && *xdg ? xdg : std::string(home ? home : ".") + "/.config";
    mkdir(base.c_str(), 0700);
    app.configDir = base + "/blue-battery";
    mkdir(app.configDir.c_str(), 0700);
    app.configPath = app.configDir + "/config.ini";
    mkdir((base + "/autostart").c_str(), 0700);
    app.autostartPath = base + "/autostart/blue-battery.desktop";
}

bool writeFile(const std::string& path, const std::string& text) {
    std::string tmp = path + ".tmp";
    FILE* f = fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    return ok && rename(tmp.c_str(), path.c_str()) == 0;
}

void saveConfig() {
    if (!app.demo) writeFile(app.configPath, serializeConfig(app.config));
}

void setAutostart(bool on) {
    if (!on) {
        unlink(app.autostartPath.c_str());
        return;
    }
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    exe[n] = 0;
    writeFile(app.autostartPath, "[Desktop Entry]\nType=Application\nName=Blue Battery\nExec=\"" + std::string(exe) +
                                     "\"\nX-GNOME-Autostart-enabled=true\n");
}

// Desktop dark-mode preference through the settings portal; dark if unknown.
bool systemDark() {
    static long long checked = 0;
    static bool dark = true;
    if (!app.sessionBus || (checked && nowMs() - checked < 30000)) return dark;
    checked = nowMs();
    DBusMessage* call = dbus_message_new_method_call("org.freedesktop.portal.Desktop",
                                                     "/org/freedesktop/portal/desktop",
                                                     "org.freedesktop.portal.Settings", "Read");
    const char* ns = "org.freedesktop.appearance";
    const char* key = "color-scheme";
    dbus_message_append_args(call, DBUS_TYPE_STRING, &ns, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID);
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(app.sessionBus, call, 500, nullptr);
    dbus_message_unref(call);
    if (!reply) return dark;
    DBusMessageIter it, inner;
    if (dbus_message_iter_init(reply, &it)) {
        while (dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_VARIANT) {
            dbus_message_iter_recurse(&it, &inner);
            it = inner;
        }
        if (dbus_message_iter_get_arg_type(&it) == DBUS_TYPE_UINT32) {
            dbus_uint32_t v = 0;
            dbus_message_iter_get_basic(&it, &v);
            dark = v != 2; // 2 = prefer light
        }
    }
    dbus_message_unref(reply);
    return dark;
}

void notify(const std::string& title, const std::string& body) {
    if (!app.sessionBus) return;
    DBusMessage* m = dbus_message_new_method_call("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                                  "org.freedesktop.Notifications", "Notify");
    DBusMessageIter it, array;
    const char* appName = "Blue Battery";
    const char* icon = "battery-caution";
    const char* summary = title.c_str();
    const char* text = body.c_str();
    dbus_uint32_t replaces = 0;
    dbus_int32_t timeout = -1;
    dbus_message_iter_init_append(m, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &appName);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &replaces);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &icon);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &summary);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_STRING, &text);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "s", &array);
    dbus_message_iter_close_container(&it, &array);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &array);
    dbus_message_iter_close_container(&it, &array);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_INT32, &timeout);
    dbus_connection_send(app.sessionBus, m, nullptr);
    dbus_connection_flush(app.sessionBus);
    dbus_message_unref(m);
}

void alertLowBatteries() {
    for (const auto& d : app.devices) {
        bool low = d.connected && d.battery >= 0 && d.battery <= app.config.lowThreshold && !d.charging;
        if (!low) {
            if (d.charging || d.battery > app.config.lowThreshold + 5) app.warned.erase(d.id);
            continue;
        }
        if (!app.config.notifyLow || app.config.hidden.count(d.id) || !app.warned.insert(d.id).second) continue;
        notify("Low battery", d.name + " is at " + std::to_string(d.battery) + "%");
    }
}

// ---------------------------------------------------------------- windows

Atom atom(const char* name) { return XInternAtom(app.display, name, False); }

void initDisplay() {
    app.screen = DefaultScreen(app.display);
    app.root = RootWindow(app.display, app.screen);
    XVisualInfo info;
    if (XMatchVisualInfo(app.display, app.screen, 32, TrueColor, &info)) {
        app.visual = info.visual; // ARGB: rounded corners and translucency
        app.depth = 32;
    } else {
        app.visual = DefaultVisual(app.display, app.screen);
        app.depth = DefaultDepth(app.display, app.screen);
    }
    app.colormap = XCreateColormap(app.display, app.root, app.visual, AllocNone);

    XrmInitialize();
    if (char* resources = XResourceManagerString(app.display)) {
        XrmDatabase db = XrmGetStringDatabase(resources);
        char* type = nullptr;
        XrmValue value;
        if (db && XrmGetResource(db, "Xft.dpi", "Xft.Dpi", &type, &value) && value.addr) {
            double dpi = atof(value.addr);
            if (dpi >= 48 && dpi <= 480) app.dpiScale = float(dpi / 96.0);
        }
        if (db) XrmDestroyDatabase(db);
    }
}

Window createWindow(const char* title, const char* type, int x, int y, int w, int h) {
    XSetWindowAttributes attrs = {};
    attrs.colormap = app.colormap;
    attrs.background_pixel = 0;
    attrs.border_pixel = 0;
    attrs.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | KeyPressMask |
                       StructureNotifyMask;
    Window win = XCreateWindow(app.display, app.root, x, y, w, h, 0, app.depth, InputOutput, app.visual,
                               CWColormap | CWBackPixel | CWBorderPixel | CWEventMask, &attrs);
    XStoreName(app.display, win, title);
    XClassHint cls = {const_cast<char*>("blue-battery"), const_cast<char*>("BlueBattery")};
    XSetClassHint(app.display, win, &cls);

    struct {
        unsigned long flags, functions, decorations;
        long inputMode;
        unsigned long status;
    } motif = {2, 0, 0, 0, 0}; // no decorations
    Atom motifAtom = atom("_MOTIF_WM_HINTS");
    XChangeProperty(app.display, win, motifAtom, motifAtom, 32, PropModeReplace,
                    reinterpret_cast<unsigned char*>(&motif), 5);
    Atom windowType = atom(type);
    XChangeProperty(app.display, win, atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<unsigned char*>(&windowType), 1);
    Atom del = atom("WM_DELETE_WINDOW");
    XSetWMProtocols(app.display, win, &del, 1);
    XSizeHints hints = {};
    hints.flags = USPosition | USSize;
    hints.x = x;
    hints.y = y;
    hints.width = w;
    hints.height = h;
    XSetWMNormalHints(app.display, win, &hints);
    return win;
}

void setStates(Window win, bool onTop) {
    Atom states[4] = {atom("_NET_WM_STATE_SKIP_TASKBAR"), atom("_NET_WM_STATE_SKIP_PAGER"),
                      atom("_NET_WM_STATE_STICKY"), atom(onTop ? "_NET_WM_STATE_ABOVE" : "_NET_WM_STATE_BELOW")};
    XChangeProperty(app.display, win, atom("_NET_WM_STATE"), XA_ATOM, 32, PropModeReplace,
                    reinterpret_cast<unsigned char*>(states), 4);
}

// Changes the stacking state of a window that is already mapped.
void requestState(Window win, const char* name, bool on) {
    XEvent e = {};
    e.xclient.type = ClientMessage;
    e.xclient.window = win;
    e.xclient.message_type = atom("_NET_WM_STATE");
    e.xclient.format = 32;
    e.xclient.data.l[0] = on ? 1 : 0;
    e.xclient.data.l[1] = long(atom(name));
    e.xclient.data.l[3] = 1;
    XSendEvent(app.display, app.root, False, SubstructureRedirectMask | SubstructureNotifyMask, &e);
}

template <class Fn> void paint(const Window_& win, Fn fn) {
    cairo_surface_t* surface = cairo_xlib_surface_create(app.display, win.id, app.visual, win.w, win.h);
    cairo_t* cr = cairo_create(surface);
    cairo_push_group(cr);
    cairo_scale(cr, win.scale, win.scale);
    {
        CairoCanvas canvas(cr);
        fn(canvas);
    }
    cairo_pop_group_to_source(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

template <class Fn> void withMeasure(Fn fn) {
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    cairo_t* cr = cairo_create(surface);
    {
        CairoCanvas canvas(cr);
        fn(canvas);
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}

void paintWidget() {
    std::vector<Device> shown = visibleDevices(app.devices, app.config);
    Palette palette = makePalette(app.config, systemDark());
    Size size = {app.widget.w / app.widget.scale, app.widget.h / app.widget.scale};
    paint(app.widget, [&](Canvas& cv) { drawWidget(cv, app.config, palette, shown, size); });
}

// Recomputes size and position, then repaints.
void layoutWidget() {
    std::vector<Device> shown = visibleDevices(app.devices, app.config);
    float scale = app.dpiScale * app.config.scale / 100.0f;
    Size size = {};
    withMeasure([&](Canvas& cv) { size = widgetSize(cv, app.config, shown); });
    int w = int(std::ceil(size.w * scale)), h = int(std::ceil(size.h * scale));
    int screenW = DisplayWidth(app.display, app.screen), screenH = DisplayHeight(app.display, app.screen);
    // posX/posY remember the top-right corner.
    int x = app.config.posX == POS_UNSET ? screenW - w - int(24 * scale) : app.config.posX - w;
    int y = app.config.posY == POS_UNSET ? int(48 * scale) : app.config.posY;
    x = std::max(0, std::min(x, screenW - w));
    y = std::max(0, std::min(y, screenH - h));

    Window_& win = app.widget;
    bool create = !win.id;
    win.x = x;
    win.y = y;
    win.w = w;
    win.h = h;
    win.scale = scale;
    if (create) {
        win.id = createWindow("Blue Battery", "_NET_WM_WINDOW_TYPE_UTILITY", x, y, w, h);
        setStates(win.id, app.config.onTop);
        XMapWindow(app.display, win.id);
    }
    XMoveResizeWindow(app.display, win.id, x, y, w, h);
    paintWidget();
}

void paintPanel() {
    if (!app.panel.id) return;
    Palette palette = makePalette(app.config, systemDark());
    paint(app.panel, [&](Canvas& cv) { drawPanel(cv, app.panelState, app.config, palette, app.devices); });
}

void openPanel() {
    if (app.panel.id) {
        XRaiseWindow(app.display, app.panel.id);
        return;
    }
    int screenW = DisplayWidth(app.display, app.screen), screenH = DisplayHeight(app.display, app.screen);
    Window_& win = app.panel;
    win.scale = std::min(app.dpiScale, (screenH - 80) / PANEL_H);
    win.w = int(std::ceil(PANEL_W * win.scale));
    win.h = int(std::ceil(PANEL_H * win.scale));
    win.x = (screenW - win.w) / 2;
    win.y = (screenH - win.h) / 2;
    app.panelState.autostart = access(app.autostartPath.c_str(), F_OK) == 0;
    app.panelState.taskbarSupported = false;
    app.panelState.deviceNote = "Pair new devices in your Bluetooth settings.";
    win.id = createWindow("Blue Battery settings", "_NET_WM_WINDOW_TYPE_DIALOG", win.x, win.y, win.w, win.h);
    XMapRaised(app.display, win.id);
    paintPanel();
}

void closePanel() {
    if (!app.panel.id) return;
    XDestroyWindow(app.display, app.panel.id);
    app.panel.id = 0;
    app.sliding = false;
    saveConfig();
}

void refresh() {
    app.nextPoll = nowMs() + app.config.interval * 1000LL;
    if (app.demo) return;
    std::vector<Device> found = queryDevices(app.systemBus);
    time_t now = time(nullptr);
    char text[16] = "";
    strftime(text, sizeof text, "%H:%M:%S", localtime(&now));
    app.panelState.checkedAt = text;
    if (found != app.devices) {
        app.devices.swap(found);
        layoutWidget();
    }
    paintPanel();
    alertLowBatteries();
}

void panelHit(Hit hit, float x) {
    bool wasOnTop = app.config.onTop;
    int fx = applyHit(app.panelState, app.config, app.devices, hit, x);
    if ((fx & FX_SAVE) && !hit.slider) saveConfig();
    if (fx & FX_QUIT) {
        app.running = false;
        return;
    }
    if (fx & FX_CLOSE) {
        closePanel();
        return;
    }
    if (fx & FX_AUTOSTART) setAutostart(app.panelState.autostart);
    if (fx & FX_TIMER) app.nextPoll = nowMs() + app.config.interval * 1000LL;
    if (wasOnTop != app.config.onTop) {
        requestState(app.widget.id, "_NET_WM_STATE_ABOVE", app.config.onTop);
        requestState(app.widget.id, "_NET_WM_STATE_BELOW", !app.config.onTop);
    }
    if (fx & FX_WIDGET) layoutWidget();
    if (fx & FX_REFRESH) refresh();
    if (fx & FX_REDRAW) paintPanel();
}

void startDrag(const Window_& win, const XButtonEvent& e) {
    app.dragging = true;
    app.dragMoved = false;
    app.dragWindow = win.id;
    app.dragRootX = e.x_root;
    app.dragRootY = e.y_root;
    Window child;
    XTranslateCoordinates(app.display, win.id, app.root, 0, 0, &app.dragWinX, &app.dragWinY, &child);
}

void handleEvent(XEvent& e) {
    Window id = e.xany.window;
    bool onPanel = app.panel.id && id == app.panel.id;
    switch (e.type) {
    case Expose:
        if (e.xexpose.count == 0) onPanel ? paintPanel() : paintWidget();
        break;
    case ButtonPress: {
        const XButtonEvent& b = e.xbutton;
        if (onPanel) {
            if ((b.button == Button4 || b.button == Button5) && app.panelState.tab == 2) {
                app.panelState.scroll += b.button == Button4 ? -1 : 1;
                paintPanel();
            }
            if (b.button != Button1) break;
            float x = b.x / app.panel.scale, y = b.y / app.panel.scale;
            if (const Hit* h = hitTest(app.panelState, x, y)) {
                Hit copy = *h;
                if (copy.slider) {
                    app.sliding = true;
                    app.slider = copy;
                }
                panelHit(copy, x);
            } else if (y < PANEL_HEADER) {
                startDrag(app.panel, b);
            }
        } else if (b.button == Button3) {
            openPanel();
        } else if (b.button == Button1) {
            if (app.lastClick && b.time - app.lastClick < 400) {
                app.lastClick = 0;
                openPanel();
            } else {
                app.lastClick = b.time;
                if (!app.config.locked) startDrag(app.widget, b);
            }
        }
        break;
    }
    case MotionNotify: {
        while (XCheckTypedWindowEvent(app.display, id, MotionNotify, &e)) {} // keep only the newest
        if (onPanel && app.sliding) {
            panelHit(app.slider, e.xmotion.x / app.panel.scale);
        } else if (app.dragging && id == app.dragWindow) {
            int dx = e.xmotion.x_root - app.dragRootX, dy = e.xmotion.y_root - app.dragRootY;
            if (!app.dragMoved && std::abs(dx) < 4 && std::abs(dy) < 4) break;
            app.dragMoved = true;
            XMoveWindow(app.display, id, app.dragWinX + dx, app.dragWinY + dy);
        }
        break;
    }
    case ButtonRelease:
        if (e.xbutton.button != Button1) break;
        if (app.sliding) {
            app.sliding = false;
            saveConfig();
        }
        if (app.dragging && app.dragMoved && app.dragWindow == app.widget.id) {
            int x, y;
            Window child;
            XTranslateCoordinates(app.display, app.widget.id, app.root, 0, 0, &x, &y, &child);
            app.config.posX = x + app.widget.w;
            app.config.posY = y;
            saveConfig();
        }
        app.dragging = false;
        break;
    case KeyPress:
        if (onPanel && XLookupKeysym(&e.xkey, 0) == XK_Escape) closePanel();
        break;
    case ClientMessage:
        if (Atom(e.xclient.data.l[0]) == atom("WM_DELETE_WINDOW")) {
            if (onPanel) closePanel();
            else app.running = false;
        }
        break;
    }
}

// Drains queued BlueZ signals; a relevant one schedules a refresh.
void drainBus() {
    if (!app.systemBus) return;
    dbus_connection_read_write(app.systemBus, 0);
    while (DBusMessage* m = dbus_connection_pop_message(app.systemBus)) {
        bool relevant = dbus_message_is_signal(m, "org.freedesktop.DBus.ObjectManager", "InterfacesAdded") ||
                        dbus_message_is_signal(m, "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved");
        if (dbus_message_is_signal(m, "org.freedesktop.DBus.Properties", "PropertiesChanged")) {
            const char* iface = nullptr;
            if (dbus_message_get_args(m, nullptr, DBUS_TYPE_STRING, &iface, DBUS_TYPE_INVALID))
                relevant = !strcmp(iface, "org.bluez.Device1") || !strcmp(iface, "org.bluez.Battery1");
        }
        if (relevant && !app.debounce) app.debounce = nowMs() + 1500;
        dbus_message_unref(m);
    }
}

void run() {
    if (app.systemBus) {
        dbus_bus_add_match(app.systemBus, "type='signal',sender='org.bluez'", nullptr);
        dbus_connection_flush(app.systemBus);
    }
    layoutWidget();
    refresh();
    while (app.running && !stopRequested) {
        while (app.running && XPending(app.display)) {
            XEvent e;
            XNextEvent(app.display, &e);
            handleEvent(e);
        }
        if (!app.running) break;
        drainBus();
        if (app.sessionBus) { // nothing to receive, just keep the queue empty
            dbus_connection_read_write(app.sessionBus, 0);
            while (DBusMessage* m = dbus_connection_pop_message(app.sessionBus)) dbus_message_unref(m);
        }
        long long now = nowMs();
        if ((app.debounce && now >= app.debounce) || now >= app.nextPoll) {
            app.debounce = 0;
            refresh();
            continue;
        }
        XFlush(app.display);
        if (XPending(app.display)) continue;
        pollfd fds[2] = {{ConnectionNumber(app.display), POLLIN, 0}, {-1, POLLIN, 0}};
        if (app.systemBus && !dbus_connection_get_unix_fd(app.systemBus, &fds[1].fd)) fds[1].fd = -1;
        if (app.systemBus && !dbus_connection_get_is_connected(app.systemBus)) fds[1].fd = -1;
        long long wake = app.debounce ? std::min(app.debounce, app.nextPoll) : app.nextPoll;
        poll(fds, 2, int(std::max(0LL, wake - now)));
    }
    saveConfig();
}

// ------------------------------------------------------------ command line

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char ch : s) {
        if (ch == '"' || ch == '\\') out += '\\', out += ch;
        else if (ch == '\n') out += "\\n";
        else if (static_cast<unsigned char>(ch) >= 0x20) out += ch;
    }
    return out;
}

// One JSON line for Waybar and similar panels: the way onto a Linux taskbar.
void printWaybar() {
    std::string text, tip;
    int lowest = -1;
    for (const auto& d : visibleDevices(app.devices, app.config)) {
        if (!d.connected) continue;
        std::string value = d.battery >= 0 ? std::to_string(d.battery) + "%" : "?";
        if (d.battery >= 0) {
            text += (text.empty() ? "" : "  ") + value;
            if (lowest < 0 || d.battery < lowest) lowest = d.battery;
        }
        tip += (tip.empty() ? "" : "\n") + d.name + ": " + value + (d.charging ? " (charging)" : "");
    }
    // Waybar renders text as Pango markup.
    auto markup = [](const std::string& s) {
        std::string out;
        for (char ch : s) {
            if (ch == '&') out += "&amp;";
            else if (ch == '<') out += "&lt;";
            else if (ch == '>') out += "&gt;";
            else out += ch;
        }
        return out;
    };
    printf("{\"text\":\"%s\",\"tooltip\":\"%s\",\"class\":\"%s\",\"percentage\":%d}\n", jsonEscape(text).c_str(),
           jsonEscape(markup(tip)).c_str(), lowest >= 0 && lowest <= app.config.lowThreshold ? "low" : "normal",
           lowest < 0 ? 0 : lowest);
}

void renderSamples(const std::string& dir) {
    mkdir(dir.c_str(), 0755);
    std::vector<Device> devices = demoDevices();
    auto png = [&](const std::string& name, Size size, auto fn) {
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, int(size.w * 2), int(size.h * 2));
        cairo_t* cr = cairo_create(s);
        cairo_scale(cr, 2, 2);
        {
            CairoCanvas cv(cr);
            fn(cv);
        }
        cairo_surface_write_to_png(s, (dir + "/" + name + ".png").c_str());
        cairo_destroy(cr);
        cairo_surface_destroy(s);
    };
    Config c;
    c.theme = THEME_DARK;
    c.opacity = 100;
    Palette p = makePalette(c, true);
    const char* styles[] = {"list", "rings", "compact"};
    for (int i = 0; i < 3; i++) {
        c.style = i;
        Size size = {};
        withMeasure([&](Canvas& cv) { size = widgetSize(cv, c, devices); });
        png(styles[i], size, [&](Canvas& cv) { drawWidget(cv, c, p, devices, size); });
    }
    PanelState st;
    png("settings", {PANEL_W, PANEL_H}, [&](Canvas& cv) { drawPanel(cv, st, c, p, devices); });
}

bool alreadyRunning() {
    const char* runtime = getenv("XDG_RUNTIME_DIR");
    std::string path = (runtime && *runtime ? std::string(runtime) : app.configDir) + "/blue-battery.lock";
    int fd = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) != 0; // held until exit
}

DBusConnection* connectBus(DBusBusType type) {
    DBusConnection* c = dbus_bus_get(type, nullptr);
    if (c) dbus_connection_set_exit_on_disconnect(c, FALSE);
    return c;
}

} // namespace

int main(int argc, char** argv) {
    bool list = false, waybar = false, settings = false;
    std::string renderDir;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--demo") app.demo = true;
        else if (a == "--list") list = true;
        else if (a == "--waybar") waybar = true;
        else if (a == "--settings") settings = true;
        else if (a == "--render" && i + 1 < argc) renderDir = argv[++i];
        else {
            printf("usage: blue-battery [--settings] [--list] [--waybar] [--demo] [--render DIR]\n");
            return a == "--help" || a == "-h" ? 0 : 2;
        }
    }
    if (!renderDir.empty()) {
        renderSamples(renderDir);
        return 0;
    }

    initPaths();
    loadConfigFile(app.configPath, app.config);
    app.config.mode = MODE_FLOATING; // no portable way to sit inside a Linux panel
    app.systemBus = connectBus(DBUS_BUS_SYSTEM);
    if (app.demo) app.devices = demoDevices();
    else if (list || waybar) app.devices = queryDevices(app.systemBus);

    if (list) {
        for (const auto& d : app.devices)
            printf("%s\t%s\t%s\t%d%s\n", d.id.c_str(), d.name.c_str(), d.connected ? "connected" : "disconnected",
                   d.battery, d.charging ? "\tcharging" : "");
        return 0;
    }
    if (waybar) {
        printWaybar();
        return 0;
    }

    if (alreadyRunning()) {
        fprintf(stderr, "blue-battery is already running\n");
        return 0;
    }
    app.display = XOpenDisplay(nullptr);
    if (!app.display) {
        fprintf(stderr, "blue-battery: cannot open the X display (on Wayland, enable XWayland)\n");
        return 1;
    }
    app.sessionBus = connectBus(DBUS_BUS_SESSION);
    signal(SIGINT, onSignal);
    signal(SIGTERM, onSignal);
    initDisplay();
    if (settings) openPanel();
    run();
    XCloseDisplay(app.display);
    return 0;
}
