#pragma once

class AsyncWebServer;

namespace fw::web {

// GET /api/v1/log?after=N: the lines of the log after number N, as many as fit:
// {"start":S,"now":millis,"lines":[[number,millis,severity,times,"text"],...],"more":bool}
// S is another one after each start of the device, and the numbers begin again. It needs
// a login: the log can name networks and the position. Built only with the feature syslog.
void registerLogApi(AsyncWebServer &server);

} // namespace fw::web
