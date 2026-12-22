#pragma once

#include <Arduino.h>
#include <cstddef>
#include <cstdint>

class AsyncWebServerRequest;

namespace fw::web {

// POST /update. The upload callback writes only for a request that is logged in
// and that started the update, and a lost connection ends the update. After a good one
// the device restarts as soon as the answer has gone. A failure has its reason as text.
void handleFirmware(AsyncWebServerRequest *request, const String &filename,
                    size_t index, uint8_t *data, size_t len, bool final);
void finishFirmware(AsyncWebServerRequest *request);

} // namespace fw::web
