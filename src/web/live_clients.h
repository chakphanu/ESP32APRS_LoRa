#pragma once

class AsyncWebServer;

namespace fw::web {

// The live streams: tables for the old pages on the first server, and the WebSockets
// of the packets and the GNSS receiver on the second one.
void registerLive(AsyncWebServer &pages, AsyncWebServer &sockets);

} // namespace fw::web
