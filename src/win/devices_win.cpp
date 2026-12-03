// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
// Windows device discovery. Battery sources, in order:
//   1. the PnP battery property Windows keeps for hands-free and most LE devices
//   2. the GATT Battery Service (LE devices)
//   3. the HID input report of PlayStation controllers
#include "devices_win.h"

#include <windows.h>

#include <bluetoothapis.h>
#include <bluetoothleapis.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <setupapi.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "util_win.h"

namespace bb {
namespace {

const DEVPROPKEY KEY_BATTERY = {{0x104EA319, 0x6EE2, 0x4701, {0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5}}, 2};
const DEVPROPKEY KEY_CONNECTED = {{0x83DA6326, 0x97A6, 0x4088, {0x94, 0x53, 0xA1, 0x92, 0x3F, 0x57, 0x3B, 0x29}}, 15};
const DEVPROPKEY KEY_CONTAINER = {{0x8C7ED206, 0x3F8A, 0x4827, {0xB3, 0xAB, 0xAE, 0x9E, 0x1F, 0xAE, 0xFC, 0x6C}}, 2};
const DEVPROPKEY KEY_FRIENDLY = {{0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};
const GUID GATT_SERVICE_INTERFACE = {0x6E3BB679, 0x4372, 0x40C8, {0x9E, 0xAA, 0x45, 0x09, 0xDF, 0x26, 0x0C, 0xD8}};

std::string guidKey(const GUID& g) { return std::string(reinterpret_cast<const char*>(&g), sizeof g); }

bool property(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key, void* out, DWORD size) {
    DEVPROPTYPE type;
    return SetupDiGetDevicePropertyW(set, &dev, &key, &type, static_cast<PBYTE>(out), size, nullptr, 0);
}

std::string containerOf(HDEVINFO set, SP_DEVINFO_DATA& dev) {
    GUID g;
    return property(set, dev, KEY_CONTAINER, &g, sizeof g) ? guidKey(g) : std::string();
}

struct Entry {
    Device dev;
    std::string container;
    bool le = false;
};
using Entries = std::map<std::string, Entry>; // by address

// Classic (BR/EDR) devices: name, class and live connection state.
void addClassic(Entries& out) {
    BLUETOOTH_DEVICE_SEARCH_PARAMS params = {};
    params.dwSize = sizeof params;
    params.fReturnAuthenticated = TRUE;
    params.fReturnRemembered = TRUE;
    params.fReturnConnected = TRUE;
    BLUETOOTH_DEVICE_INFO info = {};
    info.dwSize = sizeof info;
    HBLUETOOTH_DEVICE_FIND find = BluetoothFindFirstDevice(&params, &info);
    if (!find) return;
    do {
        char addr[13];
        snprintf(addr, sizeof addr, "%012llX", static_cast<unsigned long long>(info.Address.ullLong));
        Entry& e = out[addr];
        e.dev.id = addr;
        e.dev.name = narrow(info.szName);
        e.dev.connected = info.fConnected != 0;
        e.dev.kind = guessKind(e.dev.name, info.ulClassofDevice);
    } while (BluetoothFindNextDevice(find, &info));
    BluetoothFindDeviceClose(find);
}

// Address from "BTHENUM\DEV_001122334455\..." or "BTHLE\DEV_001122334455\...".
bool deviceNodeAddress(const std::wstring& id, std::string& addr, bool& le) {
    le = id.rfind(L"BTHLE\\DEV_", 0) == 0;
    if (!le && id.rfind(L"BTHENUM\\DEV_", 0) != 0) return false;
    size_t at = id.find(L"DEV_") + 4;
    if (id.size() < at + 12) return false;
    addr.clear();
    for (size_t i = at; i < at + 12; i++) {
        wchar_t ch = towupper(id[i]);
        if (!iswxdigit(ch)) return false;
        addr += static_cast<char>(ch);
    }
    return true;
}

// Walks the Bluetooth PnP nodes: finds LE devices and collects the battery
// property, which may sit on any node of a device's container.
void addPnp(Entries& out, std::map<std::string, int>& batteries) {
    const wchar_t* enumerators[] = {L"BTHENUM", L"BTHLE", L"BTHLEDEVICE", L"BTHHFENUM"};
    for (const wchar_t* en : enumerators) {
        HDEVINFO set = SetupDiGetClassDevsW(nullptr, en, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
        if (set == INVALID_HANDLE_VALUE) continue;
        SP_DEVINFO_DATA dev = {};
        dev.cbSize = sizeof dev;
        for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &dev); i++) {
            std::string container = containerOf(set, dev);
            BYTE level = 0;
            if (!container.empty() && property(set, dev, KEY_BATTERY, &level, sizeof level) && level <= 100)
                batteries[container] = level;

            wchar_t id[MAX_DEVICE_ID_LEN];
            if (!SetupDiGetDeviceInstanceIdW(set, &dev, id, MAX_DEVICE_ID_LEN, nullptr)) continue;
            std::string addr;
            bool le;
            if (!deviceNodeAddress(id, addr, le)) continue;

            signed char connected = 0; // DEVPROP_BOOLEAN
            bool known = property(set, dev, KEY_CONNECTED, &connected, sizeof connected);
            wchar_t name[256] = L"";
            property(set, dev, KEY_FRIENDLY, name, sizeof name - sizeof(wchar_t));

            Entry& e = out[addr];
            e.container = container;
            e.le = e.le || le;
            if (e.dev.id.empty()) {
                e.dev.id = addr;
                e.dev.name = narrow(name);
                e.dev.kind = guessKind(e.dev.name, 0);
            }
            if (known && connected) e.dev.connected = true;
        }
        SetupDiDestroyDeviceInfoList(set);
    }
}

// Standard LE Battery Service (0x180F) / Battery Level (0x2A19).
int readGattBattery(const wchar_t* path) {
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return -1;
    int result = -1;
    BTH_LE_GATT_SERVICE services[32];
    USHORT n = 0;
    if (BluetoothGATTGetServices(h, 32, services, &n, BLUETOOTH_GATT_FLAG_NONE) == S_OK) {
        for (USHORT s = 0; s < n && result < 0; s++) {
            if (!services[s].ServiceUuid.IsShortUuid || services[s].ServiceUuid.Value.ShortUuid != 0x180F) continue;
            BTH_LE_GATT_CHARACTERISTIC chars[8];
            USHORT m = 0;
            if (BluetoothGATTGetCharacteristics(h, &services[s], 8, chars, &m, BLUETOOTH_GATT_FLAG_NONE) != S_OK)
                continue;
            for (USHORT c = 0; c < m; c++) {
                if (!chars[c].CharacteristicUuid.IsShortUuid || chars[c].CharacteristicUuid.Value.ShortUuid != 0x2A19)
                    continue;
                alignas(BTH_LE_GATT_CHARACTERISTIC_VALUE) BYTE buf[64] = {};
                auto* value = reinterpret_cast<BTH_LE_GATT_CHARACTERISTIC_VALUE*>(buf);
                // Ask the device first so the level cannot freeze at a cached value.
                HRESULT hr = BluetoothGATTGetCharacteristicValue(h, &chars[c], sizeof buf, value, nullptr,
                                                                 BLUETOOTH_GATT_FLAG_FORCE_READ_FROM_DEVICE);
                if (hr != S_OK)
                    hr = BluetoothGATTGetCharacteristicValue(h, &chars[c], sizeof buf, value, nullptr,
                                                             BLUETOOTH_GATT_FLAG_NONE);
                if (hr == S_OK && value->DataSize >= 1 && value->Data[0] <= 100)
                    result = value->Data[0];
            }
        }
    }
    CloseHandle(h);
    return result;
}

template <class Fn> void forEachInterface(const GUID& iface, Fn fn) {
    HDEVINFO set = SetupDiGetClassDevsW(&iface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return;
    SP_DEVICE_INTERFACE_DATA data = {};
    data.cbSize = sizeof data;
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &iface, i, &data); i++) {
        alignas(SP_DEVICE_INTERFACE_DETAIL_DATA_W) BYTE buf[2048];
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf);
        detail->cbSize = sizeof *detail;
        SP_DEVINFO_DATA dev = {};
        dev.cbSize = sizeof dev;
        if (SetupDiGetDeviceInterfaceDetailW(set, &data, detail, sizeof buf, nullptr, &dev))
            fn(set, dev, detail->DevicePath);
    }
    SetupDiDestroyDeviceInfoList(set);
}

bool readReport(HANDLE h, HANDLE event, BYTE* buf, DWORD size, DWORD timeoutMs) {
    OVERLAPPED o = {};
    o.hEvent = event;
    ResetEvent(event);
    DWORD got = 0;
    if (!ReadFile(h, buf, size, nullptr, &o) && GetLastError() != ERROR_IO_PENDING) return false;
    if (WaitForSingleObject(event, timeoutMs) != WAIT_OBJECT_0) {
        CancelIo(h);
        GetOverlappedResult(h, &o, &got, TRUE); // wait for the cancel before the buffer goes away
        return false;
    }
    return GetOverlappedResult(h, &o, &got, FALSE) && got > 0;
}

// Report layouts follow the Linux hid-playstation driver.
bool decodePlayStation(const BYTE* r, bool dualsense, int& percent, bool& charging) {
    if (dualsense) {
        if (r[0] != 0x31) return false;
        BYTE status = r[2 + 52];
        int level = status & 0x0F, state = status >> 4;
        if (state == 0x2) percent = 100;
        else if (state == 0x0 || state == 0x1) percent = level * 10 + 5 > 100 ? 100 : level * 10 + 5;
        else return false; // voltage/temperature fault
        charging = state == 0x1 || state == 0x2;
        return true;
    }
    if (r[0] != 0x11) return false;
    BYTE status = r[3 + 29];
    int level = status & 0x0F;
    bool cable = (status & 0x10) != 0;
    if (cable && level > 11) return false; // charging fault
    percent = level < 10 ? level * 10 + 5 : 100;
    charging = cable;
    return true;
}

void addPlayStation(Entries& out) {
    GUID hid;
    HidD_GetHidGuid(&hid);
    forEachInterface(hid, [&](HDEVINFO set, SP_DEVINFO_DATA& dev, const wchar_t* path) {
        std::wstring lower = path;
        for (auto& ch : lower) ch = towlower(ch);
        // Bluetooth HID service only; skips every other HID device without opening it.
        if (lower.find(L"{00001124-0000-1000-8000-00805f9b34fb}") == std::wstring::npos) return;
        if (lower.find(L"vid&0002054c") == std::wstring::npos) return;
        bool dualsense = lower.find(L"pid&0ce6") != std::wstring::npos || lower.find(L"pid&0df2") != std::wstring::npos;
        bool ds4 = lower.find(L"pid&05c4") != std::wstring::npos || lower.find(L"pid&09cc") != std::wstring::npos;
        if (!dualsense && !ds4) return;

        std::string container = containerOf(set, dev);
        Entry* entry = nullptr;
        for (auto& kv : out)
            if (!container.empty() && kv.second.container == container) entry = &kv.second;
        if (!entry || !entry->dev.connected || entry->dev.battery >= 0) return;

        HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        BYTE report[1024] = {};
        DWORD want = 78, featureSize = 64;
        PHIDP_PREPARSED_DATA pre;
        if (HidD_GetPreparsedData(h, &pre)) {
            HIDP_CAPS caps = {};
            if (HidP_GetCaps(pre, &caps) == HIDP_STATUS_SUCCESS) {
                if (caps.InputReportByteLength <= sizeof report) want = caps.InputReportByteLength;
                if (caps.FeatureReportByteLength <= sizeof report) featureSize = caps.FeatureReportByteLength;
            }
            HidD_FreePreparsedData(pre);
        }
        bool asked = false;
        for (int attempt = 0; attempt < 8; attempt++) {
            if (!readReport(h, event, report, want, 400)) break;
            int percent;
            bool charging;
            if (decodePlayStation(report, dualsense, percent, charging)) {
                entry->dev.battery = percent;
                entry->dev.charging = charging;
                break;
            }
            if (report[0] == 0x01 && !asked) {
                // Over Bluetooth the pad sends a short report until the host reads
                // the calibration feature report; the full one carries the battery.
                BYTE feature[1024] = {};
                feature[0] = 0x05; // the same id on DualSense and DualShock 4 over Bluetooth
                HidD_GetFeature(h, feature, featureSize);
                asked = true;
            }
        }
        CloseHandle(event);
        CloseHandle(h);
    });
}

} // namespace

std::vector<Device> queryDevices(bool readPlayStation) {
    Entries entries;
    std::map<std::string, int> batteries; // by container
    addClassic(entries);
    addPnp(entries, batteries);

    for (auto& kv : entries) {
        auto it = batteries.find(kv.second.container);
        // Windows keeps the last value after disconnect, so only trust it live.
        if (kv.second.dev.connected && it != batteries.end()) kv.second.dev.battery = it->second;
    }

    forEachInterface(GATT_SERVICE_INTERFACE, [&](HDEVINFO set, SP_DEVINFO_DATA& dev, const wchar_t* path) {
        std::wstring lower = path;
        for (auto& ch : lower) ch = towlower(ch);
        if (lower.find(L"{0000180f-0000-1000-8000-00805f9b34fb}") == std::wstring::npos) return; // Battery Service only
        std::string container = containerOf(set, dev);
        for (auto& kv : entries) {
            Entry& e = kv.second;
            if (e.le && e.dev.connected && e.dev.battery < 0 && !container.empty() && e.container == container)
                e.dev.battery = readGattBattery(path);
        }
    });

    if (readPlayStation) addPlayStation(entries);

    std::vector<Device> out;
    for (auto& kv : entries)
        if (!kv.second.dev.name.empty()) out.push_back(kv.second.dev);
    sortDevices(out);
    return out;
}

} // namespace bb
