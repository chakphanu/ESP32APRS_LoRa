#pragma once

class AsyncWebServer;

namespace fw::web {

// What only a user of the device may do or read. Every route needs the login.
void registerDeviceApi(AsyncWebServer &server);

} // namespace fw::web
