#include "api.h"
#include "api_dashboard.h"
#include "api_reply.h"
#include "json_object.h"
#include "board/profile.h"
#include "config.h"
#include "core/features.h"
#include "config/pin_uses.h"
#include "config/wiring.h"
#include "config_persistence.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position/gnss.h"
#include "position/ui.h"
#include "radio/setup.h"
#include "sensors/monitor.h"
#include "sensors/support.h"
#include "settings/groups.h"
#include "settings/ports.h"
#include "weather/live.h"
#include "wireguard_vpn.h"
#include "display/present.h"
#include <Arduino.h>
#include <esp_timer.h>
#include <ESPAsyncWebServer.h>
#include <radio_status.h>
#include <cstring>
#include <ctime>
#include <memory>
#include <new>
#include "network/modem.h"

namespace fw::web {
namespace {

// The settings these answers show, copied so that no lock is held afterwards.
struct Shown
{
    char host[sizeof(config.host_name)];
    char language[sizeof(config.web_language)];
    bool igate, digi, tracker, weather, gnss, insecure, logPage;
    uint8_t ports[SENSOR_NUMBER]; // the input of each sensor row
};

bool copyShown(Shown &out)
{
    const settings::Read read;
    if (!read)
        return false;
    std::memcpy(out.host, config.host_name, sizeof(out.host));
    out.host[sizeof(out.host) - 1] = '\0';
    std::memcpy(out.language, config.web_language, sizeof(out.language));
    out.language[sizeof(out.language) - 1] = '\0';
    out.igate = config.igate_en;
    out.digi = config.digi_en;
    out.tracker = config.trk_en;
    out.weather = config.wx_en;
    out.gnss = config.gnss_enable;
    out.insecure = config.message_commands == CommandMode::Insecure;
    out.logPage = config.syslog_log_page;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        out.ports[i] = config.sensor[i].port;
    return true;
}

constexpr uint8_t radios = feature::radios;

bool describeSystem(JsonObject &json, const Shown &shown)
{
    board::PinMask pins = 0;
    if (const settings::Read read; read)
        pins = settings::freePins(config);
    else
        return false;
    json.text("host", shown.host[0] ? shown.host : "ESP32APRS_LoRa");
    json.text("version", VERSION VERSION_BUILD);
    json.text("language", shown.language);
    json.flag("vpn", feature::vpn);
    json.flag("mqtt", feature::mqtt);
    json.flag("bluetooth", feature::bluetooth);
    json.flag("radio2", feature::rf2);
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
    json.flag("modem", feature::pppos);
    json.flag("battery", board::hasBattery);
    json.flag("log", feature::logFile);
    if constexpr (feature::syslog)
    {
        json.flag("syslog", true);
        json.flag("log_page", shown.logPage);
    }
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
    if constexpr (feature::vpn)
    {
        const bool up = wireguard_connected();
        json.flag("vpn", up);
        json.flag("vpn_waits", !up && wireguard_active());
        static const char *const vpnStates[] = {"off", "waiting", "connecting", "online", "offline", "no_address", "bad_key"};
        const VpnStatus status = wireguard_status();
        json.text("vpn_state", vpnStates[static_cast<unsigned>(status.state)]);
        json.real("vpn_handshake", status.handshakeAge >= 0, status.handshakeAge, 0);
        json.flag("vpn_overlap", status.overlap);
    }
    if constexpr (feature::pppos)
    {
        json.flag("ppp", network::modemUp());
        const network::ModemState modem = network::modemState();
        json.text("ppp_state", modem.phase);
        json.text("ppp_reason", modem.reason);
        json.real("ppp_retry", modem.retrySeconds >= 0, modem.retrySeconds, 0);
    }
    if constexpr (feature::mqtt)
        json.flag("mqtt", network::mqttConnected());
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
    // The sensor rows of the battery and the solar panel: a page that shows those values
    // does not show the rows a second time.
    bool listed = false;
    for (unsigned i = 0; i < wx::fieldCount; ++i)
    {
        const char *key = settings::weatherSourcesGroup.fields[i].key;
        if (!live.row[i] || (std::strncmp(key, "battery_", 8) && std::strcmp(key, "solar_volt")))
            continue;
        if (!listed)
            json.beginList("energy_rows");
        listed = true;
        json.item(int{live.row[i]});
    }
    if (listed)
        json.endList();
    return true;
}

bool describeSensors(JsonObject &json, const Shown &shown)
{
    sensor::DetailedMonitor monitor;
    sensor::captureMonitor(monitor);
    if (!monitor.labelsAvailable)
        return false;
    // The usual address of a BME280 or BMP280 on this board.
    json.number("bme_address", board::profile.bmeAddress);
    const uint32_t now = millis();
    // Seconds, not millis(): a sensor can stay missing for more than 49.7 days.
    const uint32_t uptimeS = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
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
        json.real("age", known, uptimeS - row.sampledS, 0);
        json.flag("old", monitor.sampleOld(i, now));
        json.flag("unlikely", monitor.sampleUnlikely(i));
        json.flag("served", monitor.labels[i].served);
        json.number("type", monitor.labels[i].type);
        json.number("note", monitor.labels[i].note);
        // Only said of a row whose input this firmware does not have.
        if (!sensor::portSupported(shown.ports[i]))
            json.flag("supported", false);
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
    // Every input by its stored number, also those that this firmware does not have. The
    // address is the usual one, for a row that gets the input.
    json.beginList("inputs");
    for (unsigned i = 0; i < sensor::inputFamilyCount(); ++i)
    {
        const sensor::InputFamily family = sensor::inputFamily(i);
        json.beginItem();
        json.beginList("ports");
        for (unsigned port = 0; port < family.portCount; ++port)
            json.item(int{family.ports[port]});
        json.endList();
        json.text("kind", family.address);
        json.number("address", family.usual);
        if (family.highest)
        {
            json.number("min", family.lowest);
            json.number("max", family.highest);
        }
        json.flag("supported", family.supported);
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
    {"/api/v1/system", 704, describeSystem},
    {"/api/v1/state", 384, describeState},
    {"/api/v1/gnss", 384, describeGnss},
    {"/api/v1/radio", 512, describeRadio},
    {"/api/v1/weather", 1536, describeWeather},
    {"/api/v1/sensors", 3584, describeSensors},
    {"/api/v1/sensor_types", 3072, describeSensorTypes},
    {"/api/v1/dashboard", 2048, [](JsonObject &json, const Shown &) { return describeDevice(json); }},
    {"/api/v1/statistics", 512, [](JsonObject &json, const Shown &) { return describeStatistics(json); }},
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
