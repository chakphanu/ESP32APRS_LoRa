#pragma once

class AsyncWebServer;

namespace fw::web {

// What only a user of the device may do or read. Every route needs the login.
//
//   GET  device/id       the name of the device for a VPN service
//   POST device/restart  answers {} and restarts when the browser has the answer
//   POST device/factory  the same with the factory settings, which it saves before
//   POST device/reload   reads the settings file again
//   POST device/time     {"utc":1767225600} sets the clock
void registerDeviceApi(AsyncWebServer &server);

} // namespace fw::web
