// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
#include "devices_linux.h"

#include <dirent.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

namespace bb {
namespace {

std::string addressId(const std::string& text) {
    std::string out;
    for (char ch : text) {
        if (ch >= 'a' && ch <= 'f') ch -= 32;
        if ((ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'F')) out += ch;
    }
    return out;
}

struct Found {
    Device dev;
    bool isDevice = false, paired = false;
    int battery = -1;
    unsigned cod = 0;
    std::string icon;
};

Kind kindFromIcon(const std::string& icon, Kind fallback) {
    if (icon == "audio-headset" || icon == "audio-headphones") return Kind::Headphones;
    if (icon == "audio-card") return Kind::Speaker;
    if (icon == "input-mouse") return Kind::Mouse;
    if (icon == "input-keyboard") return Kind::Keyboard;
    if (icon == "input-gaming") return Kind::Gamepad;
    if (icon == "input-tablet") return Kind::Pen;
    if (icon == "phone") return Kind::Phone;
    return fallback;
}

void readProperties(DBusMessageIter* dict, const char* iface, Found& f) {
    bool device = strcmp(iface, "org.bluez.Device1") == 0;
    bool battery = strcmp(iface, "org.bluez.Battery1") == 0;
    if (!device && !battery) return;
    if (device) f.isDevice = true;
    for (; dbus_message_iter_get_arg_type(dict) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(dict)) {
        DBusMessageIter entry, variant;
        dbus_message_iter_recurse(dict, &entry);
        const char* key = nullptr;
        dbus_message_iter_get_basic(&entry, &key);
        dbus_message_iter_next(&entry);
        dbus_message_iter_recurse(&entry, &variant);
        int type = dbus_message_iter_get_arg_type(&variant);
        if (type == DBUS_TYPE_STRING) {
            const char* v = nullptr;
            dbus_message_iter_get_basic(&variant, &v);
            if (device && !strcmp(key, "Address")) f.dev.id = addressId(v);
            else if (device && !strcmp(key, "Alias")) f.dev.name = v;
            else if (device && !strcmp(key, "Icon")) f.icon = v;
        } else if (type == DBUS_TYPE_BOOLEAN) {
            dbus_bool_t v = FALSE;
            dbus_message_iter_get_basic(&variant, &v);
            if (device && !strcmp(key, "Connected")) f.dev.connected = v;
            else if (device && !strcmp(key, "Paired")) f.paired = v;
        } else if (type == DBUS_TYPE_BYTE && battery && !strcmp(key, "Percentage")) {
            unsigned char v = 0;
            dbus_message_iter_get_basic(&variant, &v);
            if (v <= 100) f.battery = v;
        } else if (type == DBUS_TYPE_UINT32 && device && !strcmp(key, "Class")) {
            dbus_uint32_t v = 0;
            dbus_message_iter_get_basic(&variant, &v);
            f.cod = v;
        }
    }
}

void readBluez(DBusConnection* bus, std::map<std::string, Device>& out) {
    if (!bus) return;
    DBusMessage* call = dbus_message_new_method_call("org.bluez", "/", "org.freedesktop.DBus.ObjectManager",
                                                     "GetManagedObjects");
    if (!call) return;
    DBusMessage* reply = dbus_connection_send_with_reply_and_block(bus, call, 3000, nullptr);
    dbus_message_unref(call);
    if (!reply) return; // BlueZ not running

    DBusMessageIter root, objects;
    if (dbus_message_iter_init(reply, &root) && dbus_message_iter_get_arg_type(&root) == DBUS_TYPE_ARRAY) {
        dbus_message_iter_recurse(&root, &objects);
        for (; dbus_message_iter_get_arg_type(&objects) == DBUS_TYPE_DICT_ENTRY; dbus_message_iter_next(&objects)) {
            DBusMessageIter object, interfaces;
            dbus_message_iter_recurse(&objects, &object);
            dbus_message_iter_next(&object); // skip the path
            dbus_message_iter_recurse(&object, &interfaces);
            Found f;
            for (; dbus_message_iter_get_arg_type(&interfaces) == DBUS_TYPE_DICT_ENTRY;
                 dbus_message_iter_next(&interfaces)) {
                DBusMessageIter iface, props;
                dbus_message_iter_recurse(&interfaces, &iface);
                const char* name = nullptr;
                dbus_message_iter_get_basic(&iface, &name);
                dbus_message_iter_next(&iface);
                dbus_message_iter_recurse(&iface, &props);
                readProperties(&props, name, f);
            }
            if (!f.isDevice || f.dev.id.empty() || (!f.paired && !f.dev.connected)) continue;
            f.dev.kind = kindFromIcon(f.icon, guessKind(f.dev.name, f.cod));
            if (f.dev.connected) f.dev.battery = f.battery;
            out[f.dev.id] = f.dev;
        }
    }
    dbus_message_unref(reply);
}

std::string readLine(const std::string& path) {
    FILE* f = fopen(path.c_str(), "r");
    if (!f) return std::string();
    char buf[128] = "";
    if (!fgets(buf, sizeof buf, f)) buf[0] = 0;
    fclose(f);
    buf[strcspn(buf, "\r\n")] = 0;
    return buf;
}

// The first aa:bb:cc:dd:ee:ff inside a power_supply name.
std::string addressIn(const std::string& name) {
    for (size_t i = 0; i + 17 <= name.size(); i++) {
        bool match = true;
        for (size_t k = 0; k < 17 && match; k++) {
            char ch = name[i + k];
            match = (k % 3 == 2) ? ch == ':' : isxdigit(static_cast<unsigned char>(ch)) != 0;
        }
        if (match) return addressId(name.substr(i, 17));
    }
    return std::string();
}

void readSysfs(std::map<std::string, Device>& out) {
    const std::string base = "/sys/class/power_supply";
    DIR* dir = opendir(base.c_str());
    if (!dir) return;
    while (dirent* e = readdir(dir)) {
        if (e->d_name[0] == '.') continue;
        std::string path = base + "/" + e->d_name;
        if (readLine(path + "/scope") != "Device") continue;
        std::string id = addressIn(e->d_name);
        if (id.empty()) id = addressId(addressIn(readLine(path + "/serial_number")));
        auto it = out.find(id);
        if (it == out.end() || !it->second.connected) continue;
        std::string capacity = readLine(path + "/capacity");
        std::string status = readLine(path + "/status");
        if (it->second.battery < 0 && !capacity.empty()) {
            int v = atoi(capacity.c_str());
            if (v >= 0 && v <= 100) it->second.battery = v;
        }
        it->second.charging = status == "Charging" || status == "Full";
    }
    closedir(dir);
}

} // namespace

std::vector<Device> queryDevices(DBusConnection* systemBus) {
    std::map<std::string, Device> found;
    readBluez(systemBus, found);
    readSysfs(found);
    std::vector<Device> out;
    for (auto& kv : found) out.push_back(kv.second);
    sortDevices(out);
    return out;
}

} // namespace bb
