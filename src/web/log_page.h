#pragma once

#include <cstddef>

class AsyncWebServerRequest;

namespace fw::web {

class JsonObject;

#ifdef LOG_FILE
// GET /logram?kind=trk|igate|digi|wx shows the newest rows of the RAM log as
// text. With &download=1 it sends all of them as a CSV file. A last line that
// starts with # tells how many rows were lost while a slow client read.
void handleRamLog(AsyncWebServerRequest *request);

// Its size, and the rows and the times of each kind, in less than 600 bytes.
void describeRamLog(JsonObject &json);

void clearRamLog();
#else
inline void handleRamLog(AsyncWebServerRequest *) {}
inline void describeRamLog(JsonObject &) {}
inline void clearRamLog() {}
#endif

} // namespace fw::web
