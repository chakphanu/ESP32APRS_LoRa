#pragma once

class AsyncWebServer;

namespace fw::web {

// GET /api/v1/memory: the RAM of the chip, the heap, who has noted how much in the memory
// ledger and the stacks. It needs a login, as the page About does.
void registerMemoryApi(AsyncWebServer &server);

} // namespace fw::web
