#pragma once

#include <cstddef>

class AsyncWebServerRequest;

namespace fw::web {

// GET /logram?kind=trk|igate|digi|wx shows the newest rows of the RAM log as
// text. With &download=1 it sends all of them as a CSV file. A last line that
// starts with # tells how many rows were lost while a slow client read.
void handleRamLog(AsyncWebServerRequest *request);

// Append the "RAM LOG" table of the storage page to html, which has room for
// ramLogTableCapacity more bytes, terminator included.
constexpr size_t ramLogTableCapacity = 2048;
void appendRamLogTable(char *html);

} // namespace fw::web
