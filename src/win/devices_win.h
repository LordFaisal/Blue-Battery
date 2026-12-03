// Blue Battery - Copyright (C) 2026 LordFaisal
// SPDX-License-Identifier: GPL-3.0-only
// Additional attribution term (GPL section 7(b)): see NOTICE.
#pragma once
#include <vector>

#include "../core/model.h"

namespace bb {

// Lists paired Bluetooth devices with whatever battery information Windows or
// the device itself provides. Blocking; call from a worker thread.
std::vector<Device> queryDevices(bool readPlayStation);

} // namespace bb
