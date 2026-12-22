#include "api.h"
#include "json_object.h"
#include "config.h"
#include "config_persistence.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position/gnss.h"
#include "RadioStatus.hpp"
#include "wireguard_vpn.h"
#include <ESPAsyncWebServer.h>
#include <PPP.h>
#include <cstring>
#include <iostream>

Configuration config;
PubSubClient clientMQTT;
static bool busy = false, held = false, uplink = false, feed = false, tunnel = false;
static fw::data::ReadStatus positionStatus = fw::data::ReadStatus::Empty;
static fw::position::PositionData current{};

// A settings guard that refuses while busy and shows if it is still held.
fw::settings::Edit::Edit(bool) : locked_(!busy) { held = locked_; }
fw::settings::Edit::~Edit() { held = false; }
bool aprsUplinkActive() { assert(!held); return uplink; }
bool aprsFeedActive() { assert(!held); return feed; }
bool wireguard_active() { assert(!held); return tunnel; }
fw::data::ReadStatus fw::gnss::copyLatest(fw::position::PositionSnapshot &out)
{
    assert(!held);
    if (positionStatus == fw::data::ReadStatus::Ok)
        out.value = current;
    return positionStatus;
}

static fw::radio::RadioStatus radioMock[2] = {};
fw::radio::RadioStatus APRS_radioStatus(uint8_t channel)
{
    assert(!held && (channel == 1 || channel == 2));
    return radioMock[channel - 1];
}

static AsyncWebServer server;

static std::string get(const std::string &path, int status = 200, size_t step = 7)
{
    AsyncWebServerRequest request;
    server.routes.at(path)(&request);
    const auto &response = *request.response;
    assert(!held && response.status == status && response.type == "application/json");
    if (status != 200)
        return response.text;
    assert(response.headers.at("Cache-Control") == "no-store");
    std::string text;
    uint8_t part[64];
    while (const size_t count = response.fill(part, step, text.size()))
        text.append(reinterpret_cast<char *>(part), count);
    assert(text.size() == response.length);
    return text;
}

static bool has(const std::string &text, const char *part) { return text.find(part) != std::string::npos; }

template <size_t N> static void mark(char (&field)[N]) { std::snprintf(field, N, "SECRET"); }

static void testObject()
{
    char room[64];
    fw::web::JsonObject json(room);
    json.text("a", "q\"b\\\n\x01<b>");
    json.real("n", true, 0.0 / 0.0, 1);
    json.real("r", true, -1.25, 1);
    const size_t length = json.finish();
    assert(length == std::strlen(room));
    assert(!std::strcmp(room, "{\"a\":\"q\\\"b\\\\\\u000a\\u0001<b>\",\"n\":null,\"r\":-1.2}"));
    // Every size that is too small gives nothing instead of a cut object.
    char eight[8], nine[9];
    fw::web::JsonObject tight(eight), fits(nine);
    tight.number("a", 12);
    fits.number("a", 12);
    assert(!tight.finish() && fits.finish() == 8 && !std::strcmp(nine, "{\"a\":12}"));
}

static void testRadio()
{
    using fw::radio::LinkState;
    assert(has(get("/api/v1/radio"), "{\"radio\":\"off\",\"radio_code\":0,\"radio_rx_only\":false"));
    radioMock[0] = {LinkState::Failed, false, -2};
    radioMock[1] = {LinkState::Listening, true, -13};
    const std::string both = get("/api/v1/radio");
    assert(has(both, "{\"radio\":\"failed\",\"radio_code\":-2,\"radio_rx_only\":false"));
#ifdef RF2
    assert(has(both, ",\"radio2\":\"listening\",\"radio2_code\":-13,\"radio2_rx_only\":true}"));
    assert(has(get("/api/v1/system"), "\"radio2\":true"));
#else
    assert(!has(both, "radio2") && has(get("/api/v1/system"), "\"radio2\":false"));
#endif
    // The page has words for each of these names.
    const char *names[] = {"off", "listening", "paused", "transmitting", "failed"};
    for (unsigned i = 0; i < 5; ++i)
    {
        radioMock[0].state = static_cast<LinkState>(i);
        assert(has(get("/api/v1/radio"), ("\"radio\":\"" + std::string(names[i]) + "\"").c_str()));
    }
    assert(static_cast<unsigned>(LinkState::Failed) == 4);
}

int main()
{
    testObject();
    fw::web::registerApi(server);
    testRadio();

    // Public on purpose. A route that changes something, sends something or
    // returns a secret needs a login and must not be added to this list.
    std::string known;
    for (const auto &route : server.routes)
        known += route.first + " ";
    assert(known == "/api/v1/gnss /api/v1/radio /api/v1/state /api/v1/system ");

    for (auto &station : config.wifi_sta)
    {
        mark(station.wifi_ssid);
        mark(station.wifi_pass);
    }
    mark(config.wifi_ap_ssid);
    mark(config.wifi_ap_pass);
    mark(config.wg_public_key);
    mark(config.wg_private_key);
    mark(config.wg_peer_address);
    mark(config.http_username);
    mark(config.http_password);
    mark(config.ppp_pin);
    mark(config.mqtt_user);
    mark(config.mqtt_pass);
    mark(config.msg_key);
    config.bt_pin = 736251;

    assert(has(get("/api/v1/system"), "\"host\":\"ESP32APRS_LoRa\",\"version\":\"0.9e\""));
    // The longest host name, without an end and with every byte escaped.
    std::memset(config.host_name, 1, sizeof(config.host_name));
    const std::string longest = get("/api/v1/system");
    assert(has(longest, "\\u0001\",\"version\"") && has(longest, "\"vpn\":true,\"mqtt\":true,\"radio2\":"));
    std::strcpy(config.host_name, "my \"node\"");

    assert(get("/api/v1/state") == "{\"igate\":false,\"digi\":false,\"wx\":false,\"tracker\":false,\"aprs_is\":false,"
                                   "\"aprs_is_rx\":false,\"vpn\":false,\"ppp\":false,\"mqtt\":false}");
    config.igate_en = config.digi_en = config.wx_en = config.trk_en = config.gnss_enable = true;
    feed = tunnel = PPP.up = true;
    clientMQTT.now = MQTT_CONNECTED;
    assert(has(get("/api/v1/state"), "\"tracker\":true,\"aprs_is\":false,\"aprs_is_rx\":true,\"vpn\":true,\"ppp\":true,\"mqtt\":true}"));
    uplink = true;
    assert(has(get("/api/v1/state"), "\"aprs_is\":true,\"aprs_is_rx\":false"));

    const char *unknown = "\"lat\":null,\"lon\":null,\"alt\":null,\"satellites\":null,\"hdop\":null}";
    assert(has(get("/api/v1/gnss"), "{\"enabled\":true,\"time\":") && has(get("/api/v1/gnss"), unknown));
    current.latitude = -13.7563091;
    current.longitude = 100.5017651;
    current.altitudeCm = 1234;
    current.quality = {9, 85};
    for (auto status : {fw::data::ReadStatus::Ok, fw::data::ReadStatus::Busy})
    {
        positionStatus = status;
        assert(has(get("/api/v1/gnss"), unknown)); // no valid bit, or no access
    }
    positionStatus = fw::data::ReadStatus::Ok;
    current.qualityValid = true;
    assert(has(get("/api/v1/gnss"), "\"alt\":null,\"satellites\":9,\"hdop\":0.85}"));
    current.valid = current.altitudeValid = true;
    assert(has(get("/api/v1/gnss"), "\"lat\":-13.756309,\"lon\":100.501765,\"alt\":12.3,\"satellites\":9,"));

    for (const auto &route : server.routes)
    {
        const std::string text = get(route.first, 200, 64);
        assert(!has(text, "SECRET") && !has(text, "736251"));
        std::cout << text << '\n';
    }

    busy = true;
    for (const auto &route : server.routes)
        assert(has(get(route.first, 503), "\"error\""));
    std::cerr << "Web API answers passed\n";
}
