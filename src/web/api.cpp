#include "api.h"
#include "api_dashboard.h"
#include "api_reply.h"
#include "json_object.h"
#include "board/profile.h"
#include "config.h"
#include "config/pin_uses.h"
#include "config/wiring.h"
#include "config_persistence.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position/gnss.h"
#include "position/ui.h"
#include "radio/setup.h"
#include "sensors/monitor.h"
#include "settings/groups.h"
#include "settings/ports.h"
#include "weather/live.h"
#include "wireguard_vpn.h"
#include "display/present.h"
#include <Arduino.h>
#include <ESPAsyncWebServer.h>
#include <radio_status.h>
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
    bool igate, digi, tracker, weather, gnss, insecure;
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
    out.insecure = config.message_commands == CommandMode::Insecure;
    return true;
}

#ifdef RF2
constexpr uint8_t radios = 2;
#else
constexpr uint8_t radios = 1;
#endif

bool describeSystem(JsonObject &json, const Shown &shown)
{
    board::PinMask pins = 0;
    if (const settings::Read read; read)
        pins = settings::freePins(config);
    else
        return false;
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
#ifdef BLUETOOTH
    json.flag("bluetooth", true);
#else
    json.flag("bluetooth", false);
#endif
#ifdef RF2
    json.flag("radio2", true);
#else
    json.flag("radio2", false);
#endif
    json.beginList("radios");
    for (uint8_t i = 1; i <= radios; ++i)
    {
        const board::RadioDrive &drive = board::radioDrive(i);
        json.beginItem();
        json.text("pa", paName(drive.pa));
        // From the power of the chip to that behind the PA, both in dBm.
        json.beginList("output_curve");
        for (uint8_t point = 0; point < drive.points; ++point)
            json.item(drive.curve[point].chip, drive.curve[point].output);
        json.endList();
        json.endItem();
    }
    json.endList();
#ifdef PPPOS
    json.flag("modem", true);
#else
    json.flag("modem", false);
#endif
#ifdef LOG_FILE
    json.flag("log", true);
#else
    json.flag("log", false);
#endif
    json.flag("display", display::present);
    json.flag("wired_pins", settings::wiredPins.count > 0);
    json.beginList("free_pins");
    for (int pin = 0; pin < 64; ++pin)
        if (pins >> pin & 1)
            json.item(pin);
    json.endList();
    json.number("uarts", settings::uartCount);
    json.number("i2c_buses", settings::i2cCount);
    return true;
}

bool describeState(JsonObject &json, const Shown &shown)
{
    // Every page warns while any station may command this device.
    json.flag("commands_insecure", shown.insecure);
    json.flag("igate", shown.igate);
    json.flag("digi", shown.digi);
    json.flag("wx", shown.weather);
    json.flag("tracker", shown.tracker);
    // Receive only means logged in without the right to send.
    const bool uplink = aprsUplinkActive();
    json.flag("aprs_is", uplink);
    json.flag("aprs_is_rx", !uplink && aprsFeedActive());
    static const char *const names[] = {"off", "bad_call", "connecting", "no_server", "no_answer", "lost", "read_only", "verified"};
    json.text("aprs_is_state", names[static_cast<unsigned>(aprsIsState())]);
#ifndef NO_WIREGUARD
    json.flag("vpn", wireguard_active());
#endif
#ifdef PPPOS
    json.flag("ppp", PPP.connected());
#endif
#ifdef MQTT
    json.flag("mqtt", network::mqttConnected());
#endif
    return true;
}

bool describeGnss(JsonObject &json, const Shown &shown)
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
    return true;
}

bool describeRadio(JsonObject &json, const Shown &)
{
    constexpr const char *states[] = {"off", "listening", "paused", "transmitting", "failed"};
    constexpr const char *names[][7] = {{"radio", "radio_code", "radio_rx_only", "radio_pending", "radio_power_lowered", "radio_held", "radio_unfit"},
                                        {"radio2", "radio2_code", "radio2_rx_only", "radio2_pending", "radio2_power_lowered", "radio2_held", "radio2_unfit"}};
    for (uint8_t i = 0; i < radios; ++i)
    {
        // Before the state: a setup that ends in between shows as pending once more.
        const bool pending = radio::setupPending(i + 1);
        const radio::RadioStatus now = APRS_radioStatus(i + 1);
        json.text(names[i][0], states[static_cast<unsigned>(now.state)]);
        json.number(names[i][1], now.code);
        json.flag(names[i][2], now.receiveOnly);
        json.flag(names[i][3], pending);
        json.flag(names[i][4], settings::loweredDrives >> i & 1);
        // The key of a setting that does not fit the others. Held: the radio waits for it.
        json.flag(names[i][5], radio::setupHeld(i + 1));
        json.text(names[i][6], radio::unfitSetting(i + 1));
    }
    return true;
}

// A bound field without a value is null. A field without a sensor is absent. The
// list names the values that are older than they should be.
bool describeWeather(JsonObject &json, const Shown &shown)
{
    wx::Live live;
    if (!wx::captureLive(live))
        return false;
    json.flag("enabled", shown.weather);
    for (unsigned i = 0; i < wx::fieldCount; ++i)
        if (live.bound & (uint32_t{1} << i))
        {
            const bool known = live.valid & (uint32_t{1} << i);
            json.real(settings::weatherSourcesGroup.fields[i].key, known ? live.values[i] : NAN);
        }
    json.beginList("old");
    for (unsigned i = 0; i < wx::fieldCount; ++i)
        if (live.old & (uint32_t{1} << i))
            json.item(settings::weatherSourcesGroup.fields[i].key);
    json.endList();
    return true;
}

bool describeSensors(JsonObject &json, const Shown &)
{
    sensor::DetailedMonitor monitor;
    sensor::captureMonitor(monitor);
    if (!monitor.labelsAvailable)
        return false;
    // The usual address of a BME280 or BMP280 on this board.
    json.number("bme_address", board::profile.bmeAddress);
    const uint32_t now = millis();
    json.beginList("sensors");
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        const auto &row = monitor.snapshot.value.rows[i];
        const bool known = monitor.sampleValid(i);
        json.beginItem();
        json.flag("enabled", monitor.labels[i].enabled);
        json.text("name", monitor.labels[i].parm);
        json.text("unit", monitor.labels[i].unit);
        json.number("digits", monitor.labels[i].digits);
        json.real("value", known, row.sample);
        json.real("average", monitor.averageValid(i), row.average);
        json.real("age", known, (now - row.sampledMs) / 1000, 0);
        json.flag("old", monitor.sampleOld(i, now));
        json.flag("unlikely", monitor.sampleUnlikely(i));
        json.flag("served", monitor.labels[i].served);
        json.number("type", monitor.labels[i].type);
        json.number("note", monitor.labels[i].note);
        json.endItem();
    }
    json.endList();
    return true;
}

// The usual name and the unit by the number of the type, for a row that gets another one.
bool describeSensorTypes(JsonObject &json, const Shown &)
{
    json.beginList("types");
    for (const auto &quantity : sensor::quantities)
    {
        json.beginItem();
        json.text("name", quantity.name);
        json.text("unit", sensor::unitText(quantity.unit));
        json.endItem();
    }
    json.endList();
    return true;
}

struct Route
{
    const char *path;
    size_t capacity; // for the longest answer
    bool (*describe)(JsonObject &json, const Shown &shown); // false: busy
};

constexpr Route routes[] = {
    {"/api/v1/system", 640, describeSystem},
    {"/api/v1/state", 384, describeState},
    {"/api/v1/gnss", 384, describeGnss},
    {"/api/v1/radio", 512, describeRadio},
    {"/api/v1/weather", 1536, describeWeather},
    {"/api/v1/sensors", 3584, describeSensors},
    {"/api/v1/sensor_types", 1280, describeSensorTypes},
    {"/api/v1/dashboard", 1280, [](JsonObject &json, const Shown &) { return describeDevice(json); }},
    {"/api/v1/statistics", 384, [](JsonObject &json, const Shown &) { return describeStatistics(json); }},
};

void sendAnswer(AsyncWebServerRequest *request, const Route &route)
{
    Shown shown;
    std::shared_ptr<char[]> text(new (std::nothrow) char[route.capacity]);
    if (!text || !copyShown(shown))
        return sendBusy(request);
    JsonObject json(text.get(), route.capacity);
    if (!route.describe(json, shown))
        return sendBusy(request);
    const size_t length = json.finish();
    if (!length)
        return sendProblem(request, 500, problems::answerTooLong);

    sendText(request, text, length);
}

} // namespace

void registerApi(AsyncWebServer &server)
{
    for (const Route &route : routes)
        server.on(route.path, HTTP_GET, [&route](AsyncWebServerRequest *request) { sendAnswer(request, route); });
    registerStationApi(server);
}

} // namespace fw::web
