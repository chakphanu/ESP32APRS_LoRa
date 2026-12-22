#include "api_device.h"
#include "api_reply.h"
#include "json_object.h"
#include "login.h"
#include "app/power_activity.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <WiFi.h>

namespace fw::web {
namespace {

// The name of this device for a VPN service. Whoever knows it can ask there for the
// same keys, so it is not a public answer.
void sendId(AsyncWebServerRequest *request)
{
    uint8_t mac[6] = {};
    WiFi.macAddress(mac);
    char id[13], text[32];
    snprintf(id, sizeof(id), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    JsonObject json(text);
    json.text("id", id);
    json.finish();
    AsyncWebServerResponse *response = request->beginResponse(200, "application/json", text);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

template <void (*handle)(AsyncWebServerRequest *)> void withLogin(AsyncWebServerRequest *request)
{
    if (!loggedIn(request))
        return request->requestAuthentication();
    fw::power::noteStandbyActivity();
    handle(request);
}

} // namespace

void registerDeviceApi(AsyncWebServer &server)
{
    server.on("/api/v1/device/id", HTTP_GET, withLogin<sendId>);
}

} // namespace fw::web
