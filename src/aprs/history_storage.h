#pragma once

#include "aprs/history.h"
#include "app/task_mutex.h"

// Storage allocated in setup() and retained pointers defined in main.cpp.
extern pkgListType *pkgList;
extern TelemetryType *Telemetry;

namespace fw::aprs {
// Packet rows and telemetry indices form a single consistency boundary.
extern TaskMutex historyMutex;
} // namespace fw::aprs
