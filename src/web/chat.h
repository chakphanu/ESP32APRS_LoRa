#pragma once

class AsyncWebServerRequest;

namespace fw::web {

// Sends the message of the chat form and answers with the result as text: 200, or
// 422 with the reason. The caller has checked the login.
void sendChat(AsyncWebServerRequest *request);

} // namespace fw::web
