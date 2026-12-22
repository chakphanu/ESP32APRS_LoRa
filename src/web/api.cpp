#include "api.h"
#include "api_reply.h"
#include "json_object.h"
#include "config.h"
#include "config_persistence.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position/gnss.h"
#include "position/ui.h"
#include "wireguard_vpn.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <RadioStatus.hpp>
#include <cstring>
#include <ctime>
#include <memory>
#include <new>
#ifdef PPPOS
#include <PPP.h>
#endif

namespace fw::web {
namespace {

// The settings these answers show, copied so that no lock is held afterwards.
struct Shown
{
    char host[sizeof(config.host_name)];
    bool igate, digi, tracker, weather, gnss;
};

bool copyShown(Shown &out)
{
    const settings::Read read;
    if (!read)
        return false;
    std::memcpy(out.host, config.host_name, sizeof(out.host));
    out.host[sizeof(out.host) - 1] = '\0';
    out.igate = config.igate_en;
    out.digi = config.digi_en;
    out.tracker = config.trk_en;
    out.weather = config.wx_en;
    out.gnss = config.gnss_enable;
    return true;
}

void describeSystem(JsonObject &json, const Shown &shown)
{
    json.text("host", shown.host[0] ? shown.host : "ESP32APRS_LoRa");
    json.text("version", VERSION VERSION_BUILD);
#ifdef NO_WIREGUARD
    json.flag("vpn", false);
#else
    json.flag("vpn", true);
#endif
#ifdef MQTT
    json.flag("mqtt", true);
#else
    json.flag("mqtt", false);
#endif
#ifdef RF2
    json.flag("radio2", true);
#else
    json.flag("radio2", false);
#endif
}

void describeState(JsonObject &json, const Shown &shown)
{
    json.flag("igate", shown.igate);
    json.flag("digi", shown.digi);
    json.flag("wx", shown.weather);
    json.flag("tracker", shown.tracker);
    // Receive only means logged in without the right to send.
    const bool uplink = aprsUplinkActive();
    json.flag("aprs_is", uplink);
    json.flag("aprs_is_rx", !uplink && aprsFeedActive());
#ifndef NO_WIREGUARD
    json.flag("vpn", wireguard_active());
#endif
#ifdef PPPOS
    json.flag("ppp", PPP.connected());
#endif
#ifdef MQTT
    // connected() may close the socket, which belongs to another task.
    json.flag("mqtt", clientMQTT.state() == MQTT_CONNECTED);
#endif
}

void describeGnss(JsonObject &json, const Shown &shown)
{
    position::PositionSnapshot snapshot{};
    const auto known = position::uiFields(gnss::copyLatest(snapshot), snapshot.value);
    const auto &value = snapshot.value;
    json.flag("enabled", shown.gnss);
    json.number("time", time(nullptr));
    json.real("lat", known.location, value.latitude, 6);
    json.real("lon", known.location, value.longitude, 6);
    json.real("alt", known.altitude, value.altitudeM(), 1);
    json.real("satellites", known.quality, value.quality.satellites, 0);
    json.real("hdop", known.quality, value.quality.hdop(), 2);
}

#ifdef RF2
constexpr uint8_t radios = 2;
#else
constexpr uint8_t radios = 1;
#endif

void describeRadio(JsonObject &json, const Shown &)
{
    constexpr const char *states[] = {"off", "listening", "paused", "transmitting", "failed"};
    constexpr const char *names[][3] = {{"radio", "radio_code", "radio_rx_only"}, {"radio2", "radio2_code", "radio2_rx_only"}};
    for (uint8_t i = 0; i < radios; ++i)
    {
        const radio::RadioStatus now = APRS_radioStatus(i + 1);
        json.text(names[i][0], states[static_cast<unsigned>(now.state)]);
        json.number(names[i][1], now.code);
        json.flag(names[i][2], now.receiveOnly);
    }
}

struct Route
{
    const char *path;
    void (*describe)(JsonObject &json, const Shown &shown);
};

constexpr Route routes[] = {
    {"/api/v1/system", describeSystem},
    {"/api/v1/state", describeState},
    {"/api/v1/gnss", describeGnss},
    {"/api/v1/radio", describeRadio},
};

// Holds one answer until the response has sent its last byte.
struct Answer
{
    char text[384];
    size_t length;
};

void sendAnswer(AsyncWebServerRequest *request, const Route &route)
{
    Shown shown;
    std::shared_ptr<Answer> answer(new (std::nothrow) Answer);
    if (!answer || !copyShown(shown))
        return sendBusy(request);
    JsonObject json(answer->text);
    route.describe(json, shown);
    answer->length = json.finish();
    if (!answer->length)
        return sendError(request, 500, "{\"error\":\"The answer is too long\"}");

    AsyncWebServerResponse *response = request->beginResponse(
        "application/json", answer->length, [answer](uint8_t *out, size_t capacity, size_t index) -> size_t {
            if (index >= answer->length)
                return 0;
            const size_t left = answer->length - index;
            const size_t count = left < capacity ? left : capacity;
            std::memcpy(out, answer->text + index, count);
            return count;
        });
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
}

} // namespace

void registerApi(AsyncWebServer &server)
{
    for (const Route &route : routes)
        server.on(route.path, HTTP_GET, [&route](AsyncWebServerRequest *request) { sendAnswer(request, route); });
}

} // namespace fw::web
