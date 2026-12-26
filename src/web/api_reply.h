#pragma once

#include "json_object.h"
#include "problem.h"
#include <ESPAsyncWebServer.h>
#include <cstring>
#include <memory>
#include <new>

namespace fw::web {

inline void sendJson(AsyncWebServerRequest *request, int status, const char *json)
{
    AsyncWebServerResponse *response = request->beginResponse(status, "application/json", json);
    if (status == 503)
        response->addHeader("Retry-After", "1");
    request->send(response);
}

inline void sendProblem(AsyncWebServerRequest *request, int status, const Problem &problem)
{
    char text[256];
    JsonObject json(text);
    json.text("error", problem.text);
    json.text("code", problem.code);
    json.finish();
    sendJson(request, status, text);
}

// The same for work that went well: {"done":"File uploaded successfully!","code":"uploaded"}.
inline void sendDone(AsyncWebServerRequest *request, const char *code, const char *words)
{
    char text[256];
    JsonObject json(text);
    json.text("done", words);
    json.text("code", code);
    json.finish();
    sendJson(request, 200, text);
}

inline void sendBusy(AsyncWebServerRequest *request) { sendProblem(request, 503, problems::busy); }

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

// Render only an immutable snapshot. The sizing pass and the writing pass both
// finish here. The asynchronous response owns just the bytes it will send.
template <typename Render>
void sendSizedJson(AsyncWebServerRequest *request, size_t limit, Render render)
{
    const size_t length = render(nullptr, limit);
    if (!length || length >= limit)
        return sendProblem(request, 500, problems::answerTooLong);
    const std::shared_ptr<char[]> text(new (std::nothrow) char[length + 1]);
    if (!text)
        return sendBusy(request);
    if (render(text.get(), length + 1) != length)
        return sendProblem(request, 500, problems::answerTooLong);
    sendText(request, text, length);
}

} // namespace fw::web
