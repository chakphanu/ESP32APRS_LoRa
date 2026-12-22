#include "json_body.h"
#include "api_reply.h"
#include <cstring>

namespace fw::web {

// The request keeps its body until the handler takes it, and frees it when the client
// leaves before.
static AsyncWebServerRequest *owner = nullptr;

void receiveBody(AsyncWebServerRequest *request, uint8_t *data, size_t size, size_t index, size_t total, size_t limit)
{
    if (!index && !owner && total <= limit)
    {
        request->_tempObject = std::calloc(1, total + 1);
        if (!request->_tempObject)
            return;
        owner = request;
        request->onDisconnect([request] {
            if (owner == request)
                owner = nullptr;
        });
    }
    if (owner == request && index + size <= total)
        std::memcpy(static_cast<char *>(request->_tempObject) + index, data, size);
}

Body takeBody(AsyncWebServerRequest *request)
{
    if (owner == request)
        owner = nullptr;
    Body body(static_cast<char *>(request->_tempObject), std::free);
    request->_tempObject = nullptr;
    return body;
}

bool refuseBody(AsyncWebServerRequest *request, const Body &body, size_t limit)
{
    if (request->contentLength() > limit)
        sendError(request, 413, "{\"error\":\"The request is too long\"}");
    else if (body)
        return false;
    else if (owner)
        sendBusy(request);
    else
        sendError(request, 400, "{\"error\":\"Send the values as JSON\"}");
    return true;
}

} // namespace fw::web
