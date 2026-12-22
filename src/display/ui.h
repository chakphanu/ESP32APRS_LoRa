#pragma once

#include "display/runtime.h"
#include "display/queue.h"
#include "display/present.h"

// Queue heads are consumed only for skipped or rendered records.
enum class PopupResult : uint8_t
{
    Deferred,
    Skipped,
    Rendered
};

#if FW_HAS_DISPLAY
PopupResult dispWindow(const char *line);
PopupResult dispTxWindow(txDisp txs);

bool systemDisp();
bool pkgCountDisp();
bool pkgLastDisp();
bool statisticsDisp();
bool gpsDisp();
bool radioDisp();
bool wifiDisp();
bool sensorDisp();
#endif
