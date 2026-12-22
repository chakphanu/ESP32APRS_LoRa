#pragma once

#include "board/radio_drive.h"

class AsyncWebServer;

namespace fw::web {

class JsonObject;

// Whether a power amplifier is behind the radio chip.
const char *paName(board::Pa pa);
// How the device is and how it is set up. For the dashboard, once a minute.
bool describeDevice(JsonObject &json);
// The counters that change with every packet.
bool describeStatistics(JsonObject &json);

// The heard stations, and the last packet of one of them. Public, like the answers above.
void registerStationApi(AsyncWebServer &server);

} // namespace fw::web
