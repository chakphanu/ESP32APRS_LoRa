#pragma once

#include "config.h"
#include <ESPAsyncWebServer.h>

namespace fw::web {

// The only login check of the web pages and the API. The name and password in
// the settings are compared as they are. Empty ones do not open the device:
// the browser still asks, and the user logs in with an empty name or password.
inline bool loggedIn(AsyncWebServerRequest *request)
{
    return request->authenticate(config.http_username, config.http_password);
}

} // namespace fw::web
