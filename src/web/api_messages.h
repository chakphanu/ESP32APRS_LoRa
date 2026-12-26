#pragma once

class AsyncWebServer;

namespace fw::web {

// GET /api/v1/messages            the chat, with a version
// GET /api/v1/messages?seen=N     only the version while it is still N
// POST /api/v1/messages           {"to":"N0CALL-1","text":"Hello"}
// 200 if queued, 422 for invalid input, 503 if the message could not be queued.
//
// All need a login: the device has decrypted the messages.
void registerMessagesApi(AsyncWebServer &server);

} // namespace fw::web
