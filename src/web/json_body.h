#pragma once

#include <ESPAsyncWebServer.h>
#include <cstdlib>
#include <memory>

// The body of an API request, up to a limit of the route. There is room for one at a
// time, for all routes together. Everything runs in the task of the web server.
//
//   server.on(path, HTTP_POST, handle, nullptr, receiveBody<4096>);
//
// handle() calls takeBody() first, also when it refuses the request: a client may keep
// its connection, and the next one needs the room. Then it checks the login, and then
// refuseBody() answers a request without a usable body.
namespace fw::web {

using Body = std::unique_ptr<char, decltype(&std::free)>; // ends with NUL

void receiveBody(AsyncWebServerRequest *request, uint8_t *data, size_t size, size_t index, size_t total, size_t limit);
template <size_t limit>
void receiveBody(AsyncWebServerRequest *request, uint8_t *data, size_t size, size_t index, size_t total)
{
    receiveBody(request, data, size, index, total, limit);
}

Body takeBody(AsyncWebServerRequest *request);

// True after an answer: too long, busy with the body of another client, or none.
bool refuseBody(AsyncWebServerRequest *request, const Body &body, size_t limit);

} // namespace fw::web
