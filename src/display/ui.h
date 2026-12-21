#pragma once

#include "display/runtime.h"
#include "display/queue.h"

// Queue heads are consumed only for skipped or rendered records.
enum class PopupResult : uint8_t
{
    Deferred,
    Skipped,
    Rendered
};

#if defined OLED || defined ST7735_160x80
PopupResult dispWindow(String line, uint8_t mode, bool filter);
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
