#pragma once

#include <ESPAsyncWebServer.h>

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

} // namespace fw::web
