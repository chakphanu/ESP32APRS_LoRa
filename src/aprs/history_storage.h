#pragma once

#include "aprs/history.h"
#include "app/task_mutex.h"

// Storage allocated in setup(); the pointers are in board/retained.cpp.
extern pkgListType *pkgList;
extern TelemetryType *Telemetry;
// SIGNALLISTSIZE entries, under historyMutex.
extern fw::aprs::HeardSignal *heardSignals;

namespace fw::aprs {
// Packet rows and telemetry indices form a single consistency boundary.
extern TaskMutex historyMutex;
} // namespace fw::aprs
