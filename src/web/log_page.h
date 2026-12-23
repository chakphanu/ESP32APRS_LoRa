#pragma once

#include <cstddef>

class AsyncWebServerRequest;

namespace fw::web {

class JsonObject;

// Only of the part log: call them under if constexpr (feature::logFile).
// GET /logram?kind=trk|igate|digi|wx shows the newest rows of the RAM log as
// text. With &download=1 it sends all of them as a CSV file. A last line that
// starts with # tells how many rows were lost while a slow client read.
void handleRamLog(AsyncWebServerRequest *request);

// Its size, and the rows and the times of each kind, in less than 600 bytes.
void describeRamLog(JsonObject &json);

void clearRamLog();

} // namespace fw::web
