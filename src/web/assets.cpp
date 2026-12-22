#include "assets.h"
#include <ESPAsyncWebServer.h>
#include <cstring>

namespace fw::web {
namespace {

#include "web_assets_data.h"

// The header may list several tags, and a proxy may drop the weak mark.
bool isCurrent(AsyncWebServerRequest *request, const Asset &asset)
{
    const AsyncWebHeader *header = request->getHeader("If-None-Match");
    return header && std::strstr(header->value().c_str(), asset.etag + 2) != nullptr;
}

void sendAsset(AsyncWebServerRequest *request, const Asset &asset)
{
    const bool current = isCurrent(request, asset);
    // The response reads the data from Flash while it sends.
    AsyncWebServerResponse *response = current
        ? request->beginResponse(304)
        : request->beginResponse_P(200, asset.type, asset.data, asset.size);
    if (!current)
        response->addHeader("Content-Encoding", "gzip");
    // No other site can show the page in a frame and lead the clicks of the user.
    if (!current && !std::strcmp(asset.type, "text/html"))
        response->addHeader("X-Frame-Options", "DENY");
    response->addHeader("ETag", asset.etag);
    response->addHeader("Cache-Control", "no-cache");
    request->send(response);
}

} // namespace

void registerAssets(AsyncWebServer &server)
{
    for (const Asset &asset : assets)
        server.on(asset.path, HTTP_GET, [&asset](AsyncWebServerRequest *request) { sendAsset(request, asset); });
}

} // namespace fw::web
