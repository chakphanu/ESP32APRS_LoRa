#pragma once

#include <ESPAsyncWebServer.h>
#include <cstring>
#include <memory>

namespace fw::web {

// A fixed text of this file or its caller, never a text from the client.
inline void sendError(AsyncWebServerRequest *request, int status, const char *json)
{
    AsyncWebServerResponse *response = request->beginResponse(status, "application/json", json);
    if (status == 503)
        response->addHeader("Retry-After", "1");
    request->send(response);
}

inline void sendBusy(AsyncWebServerRequest *request)
{
    sendError(request, 503, "{\"error\":\"Device busy, please retry\"}");
}

// The text lives until the response has sent its last byte.
inline void sendText(AsyncWebServerRequest *request, const std::shared_ptr<char[]> &text, size_t length)
{
    AsyncWebServerResponse *response = request->beginResponse(
        "application/json", length, [text, length](uint8_t *out, size_t capacity, size_t index) -> size_t {
            if (index >= length)
                return 0;
            const size_t left = length - index;
            const size_t count = left < capacity ? left : capacity;
            std::memcpy(out, text.get() + index, count);
            return count;
        });
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

} // namespace fw::web
