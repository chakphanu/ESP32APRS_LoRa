#pragma once

#include <cstddef>

class AsyncWebServerRequest;

namespace fw::web {

// GET /logram?kind=trk|igate|digi|wx shows the newest rows of the RAM log as
// text. With &download=1 it sends all of them as a CSV file.
void handleRamLog(AsyncWebServerRequest *request);

// Append the "RAM LOG" table of the storage page to html.
void appendRamLogTable(char *html, size_t capacity);

} // namespace fw::web
