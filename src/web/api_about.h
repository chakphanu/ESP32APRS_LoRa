#pragma once

class AsyncWebServer;

namespace fw::web {

// GET /api/v1/device/about: the board, the chip, the network and the modem. It needs
// a login, because it has the name of the network and the numbers of the SIM card.
void registerAboutApi(AsyncWebServer &server);

} // namespace fw::web
