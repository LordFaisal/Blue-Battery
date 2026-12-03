// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
#pragma once
#include <dbus/dbus.h>

#include <vector>

#include "../core/model.h"

namespace bb {

// Paired devices from BlueZ, completed with the kernel's power_supply entries
// (PlayStation controllers and other HID devices that report battery there).
std::vector<Device> queryDevices(DBusConnection* systemBus);

} // namespace bb
