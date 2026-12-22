#pragma once

class AsyncWebServer;

namespace fw::web {

// GET /api/v1/device/release      the newest firmware on the server of the author
// POST /api/v1/device/update      {"url":"http://..."} loads and installs a firmware
// GET /api/v1/device/update       whether that still runs, and why the last one failed
//
// All need a login. The device restarts after the update.
void registerOnlineUpdate(AsyncWebServer &server);

} // namespace fw::web
