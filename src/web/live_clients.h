#pragma once

class AsyncWebServer;

namespace fw::web {

// The live streams of the packets and the GNSS receiver, on the server of port 81.
void registerLive(AsyncWebServer &server);

} // namespace fw::web
