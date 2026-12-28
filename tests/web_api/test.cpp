#include "api.h"
#include "board/profile.h"
#include "config/pin_uses.h"
#include "json_object.h"
#include "config.h"
#include "config_persistence.h"
#include "network/aprs_is.h"
#include "network/mqtt.h"
#include "position/gnss.h"
#include "radio_status.h"
#include "radio/setup.h"
#include "sensors/monitor.h"
#include "sensors/support.h"
#include "sensor_families.h"
#include "sensors/snapshot.h"
#include "weather/live.h"
#include "wireguard_vpn.h"
#include <ESPAsyncWebServer.h>
#include "network/modem.h"
#include <cstring>
#include <iostream>

Configuration config;
static bool broker = false;
bool fw::network::mqttConnected() { return broker; }
static bool modemOnline = false;
bool fw::network::modemUp() { return modemOnline; }
static bool busy = false, held = false, uplink = false, feed = false, tunnel = false;
static fw::network::ModemState modemNow{"off", "", -1};
fw::network::ModemState fw::network::modemState() { assert(!held); return modemNow; }
static fw::data::ReadStatus positionStatus = fw::data::ReadStatus::Empty;
static fw::position::PositionData current{};

// A settings guard that refuses while busy and shows if it is still held.
fw::settings::Edit::Edit(bool) : locked_(!busy) { held = locked_; }
fw::settings::Edit::~Edit() { held = false; }
bool fw::settings::editsAvailable() { return true; }
bool aprsUplinkActive() { assert(!held); return uplink; }
static AprsIsState linkState = AprsIsState::Off;
AprsIsState aprsIsState() { assert(!held); return linkState; }
bool aprsFeedActive() { assert(!held); return feed; }
bool wireguard_active() { assert(!held); return tunnel; }
static bool answered = true;
bool wireguard_connected() { assert(!held); return tunnel && answered; }
static VpnStatus vpnNow{VpnState::Off, -1, false};
VpnStatus wireguard_status() { assert(!held); return vpnNow; }
fw::data::ReadStatus fw::gnss::copyLatest(fw::position::PositionSnapshot &out)
{
    assert(!held);
    if (positionStatus == fw::data::ReadStatus::Ok)
        out.value = current;
    return positionStatus;
}

static fw::radio::RadioStatus radioMock[2] = {};
static bool pendingMock[2] = {};
bool fw::radio::setupPending(uint8_t channel) { return pendingMock[channel - 1]; }
static const char *unfitMock[2] = {};
bool fw::radio::setupHeld(uint8_t channel) { return channel == 2 && unfitMock[1]; }
const char *fw::radio::unfitSetting(uint8_t channel) { return unfitMock[channel - 1]; }
fw::radio::RadioStatus APRS_radioStatus(uint8_t channel)
{
    assert(!held && (channel == 1 || channel == 2));
    return radioMock[channel - 1];
}

static fw::wx::Live live{};
static bool liveBusy = false;
bool fw::wx::captureLive(Live &out)
{
    assert(!held);
    out = live;
    return !liveBusy;
}
static fw::data::ReadStatus sensorStatus = fw::data::ReadStatus::Ok;
static fw::sensor::SensorSnapshot readings{};
uint32_t fw::sensor::requestedInputsVersion() { return 1; }
uint16_t fw::sensor::servedRows(const SensorInfo (&)[SENSOR_NUMBER]) { return 0x3fb; }
fw::data::ReadStatus fw::sensor::copyCurrent(SampleSnapshot &, uint32_t) { return sensorStatus; }
fw::data::ReadStatus fw::sensor::copyLatest(SensorSnapshot &out, uint32_t)
{
    assert(!held);
    if (sensorStatus == fw::data::ReadStatus::Ok)
        out = readings;
    return sensorStatus;
}
unsigned long millis() { return 5000; }
// As long as an answer can get: every family of the catalog with the longest values.
static bool wholeProduct = true, noInput = false;
bool fw::sensor::portSupported(uint8_t port) { return !noInput && (wholeProduct || port != PORT_CCS811_I2C0); }
unsigned fw::sensor::inputFamilyCount() { return familyCount; }
fw::sensor::InputFamily fw::sensor::inputFamily(unsigned index)
{
    const SensorFamily &family = families[index];
    return {{family.ports[0], family.ports[1]}, family.portCount, "register", 65535, 65535, 65535, wholeProduct && index};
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

// config/pin_uses.cpp has a test of its own.
fw::board::PinMask fw::settings::freePins(const Configuration &) { return fw::board::pinMask(0, 39, 47); }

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

static void testNumbers()
{
    const struct { float value; const char *text; } cases[] = {
        {161.975F, "161.975"}, {std::nextafter(161.975F, 0.0F), "161.975"}, {10.4F, "10.4"}, {100.50177F, "100.50177"},
        {-13.75631F, "-13.75631"}, {0, "0"}, {65535, "65535"}, {-999999, "-999999"}, {INFINITY, "null"}, {NAN, "null"}};
    for (const auto &item : cases)
    {
        char room[40];
        fw::web::JsonObject json(room);
        json.real("n", item.value);
        assert(json.finish() && room == "{\"n\":" + std::string(item.text) + "}");
    }
}

static void testRadio()
{
    using fw::radio::LinkState;
    assert(has(get("/api/v1/radio"), "{\"radio\":\"off\",\"radio_code\":0,\"radio_rx_only\":false,\"radio_pending\":false"));
    pendingMock[0] = true;
    radioMock[0] = {LinkState::Failed, false, -2};
    radioMock[1] = {LinkState::Listening, true, -13};
    const std::string both = get("/api/v1/radio");
    const std::string system = get("/api/v1/system");
    assert(has(both, "{\"radio\":\"failed\",\"radio_code\":-2,\"radio_rx_only\":false,\"radio_pending\":true"));
#ifdef RF2
    assert(has(both, ",\"radio2\":\"listening\",\"radio2_code\":-13,\"radio2_rx_only\":true,\"radio2_pending\":false,\"radio2_power_lowered\":false,\"radio2_held\":false,\"radio2_unfit\":null}"));
    assert(has(system, "\"radio2\":true,\"radios\":[{\"pa\":\"unknown\",\"output_curve\":[]},{\"pa\":\"unknown\",\"output_curve\":[]}],"));
#else
    assert(!has(both, "radio2") && has(system, "\"radio2\":false") && has(system, "\"bluetooth\":true"));
#ifdef T_BEAM_S3_1W
    assert(has(system, "\"radios\":[{\"pa\":\"fitted\",\"output_curve\":[[-9,3],[-6,8.6],[-5,10],[0,14],[5,18],[22,33]]}],"));
#else
    assert(has(system, "\"radios\":[{\"pa\":\"none\",\"output_curve\":[]}],"));
#endif
#endif
    unfitMock[0] = "bandwidth";
    unfitMock[1] = "freq_offset";
    const std::string unfit = get("/api/v1/radio");
    assert(has(unfit, "\"radio_held\":false,\"radio_unfit\":\"bandwidth\""));
    assert(has(unfit, "\"radio2_held\":true,\"radio2_unfit\":\"freq_offset\"}") == has(system, "\"radio2\":true"));
    unfitMock[0] = unfitMock[1] = nullptr;
    // One bit for each radio.
    for (const unsigned lowered : {1, 2})
    {
        fw::settings::loweredDrives = lowered;
        assert(has(get("/api/v1/radio"), "\"radio_power_lowered\":true") == (lowered == 1));
        assert(has(get("/api/v1/radio"), "\"radio2_power_lowered\":true") == (lowered == 2 && has(system, "\"radio2\":true")));
    }
    fw::settings::loweredDrives = 0;
    // The page has words for each of these names.
    const char *names[] = {"off", "listening", "paused", "transmitting", "failed"};
    for (unsigned i = 0; i < 5; ++i)
    {
        radioMock[0].state = static_cast<LinkState>(i);
        assert(has(get("/api/v1/radio"), ("\"radio\":\"" + std::string(names[i]) + "\"").c_str()));
    }
    assert(static_cast<unsigned>(LinkState::Failed) == 4);
}

static void testWeather()
{
    assert(get("/api/v1/weather") == "{\"enabled\":false,\"old\":[]}");
    live.bound = 1u << 3 | 1u << 4 | 1u << 8;
    live.valid = 1u << 3 | 1u << 4 | 1u << 9;
    live.values[3] = -2.25F;
    live.values[8] = live.values[9] = 5; // not valid, and not bound
    assert(get("/api/v1/weather") == "{\"enabled\":false,\"temperature\":-2.25,\"rain\":0,\"pressure\":null,\"old\":[]}");
    live.old = 1u << 3 | 1u << 4;
    assert(has(get("/api/v1/weather"), ",\"old\":[\"temperature\",\"rain\"]}"));
    liveBusy = true;
    get("/api/v1/weather", 503);
    liveBusy = false;
    // The sensor rows of the battery and of the solar panel, so that they are not shown twice.
    live.bound = 1u << 23 | 1u << 25;
    live.valid = live.old = 0;
    live.row[23] = 8;
    live.row[25] = 10;
    assert(has(get("/api/v1/weather"), "\"battery_volt\":null,\"solar_volt\":null,\"old\":[],\"energy_rows\":[8,10]}"));
    live.bound = live.valid = live.old = (1u << fw::wx::fieldCount) - 1;
    for (uint8_t &row : live.row)
        row = SENSOR_NUMBER;
    for (float &value : live.values)
        value = -1.17549435e-38F;
    get("/api/v1/weather"); // the longest answer
}

static void testSensors()
{
    std::strcpy(config.sensor[0].parm, "Temp <b>");
    std::strcpy(config.sensor[0].unit, "C");
    config.sensor[0].enable = config.sensor[1].enable = config.sensor[2].enable = true;
    config.sensor[0].type = SENSOR_TEMPERATURE;
    config.sensor[1].type = SENSOR_PRESSURE; // The reading below is in Pa, which nobody can believe.
    config.sensor_notes[1] = 4;
    readings.value.visible = 0x0b;  // row 3 has a reading and is off
    readings.value.averaged = 0x02;
    readings.value.rows[0] = {0, 9, 5000u - 40001u, 0, 1, 1, 10, false}; // the clock wrapped in between
    readings.value.rows[1] = {101325.125, 101300.5, 4999, 0, 1, 1, 10, false};
    readings.value.rows[3] = {77, 77, 1, 1, 1, 1, 10, false};
    // The uptime is 3 s here, so these samples are 40 s old and new.
    readings.value.rows[0].sampledS = 3u - 40u;
    readings.value.rows[1].sampledS = 3;
    const std::string text = get("/api/v1/sensors");
    assert(has(text, "{\"bme_address\":118,\"sensors\":[{\"enabled\":true,\"name\":\"Temp <b>\",\"unit\":\"C\",\"digits\":2,\"value\":0,\"average\":null,\"age\":40,\"old\":true,\"unlikely\":false,\"served\":true,\"type\":6,\"note\":0},"
                     "{\"enabled\":true,\"name\":\"\",\"unit\":\"\",\"digits\":2,\"value\":101325.125,\"average\":101300.5,\"age\":0,\"old\":false,\"unlikely\":true,\"served\":true,\"type\":8,\"note\":4},"
                     "{\"enabled\":true,\"name\":\"\",\"unit\":\"\",\"digits\":2,\"value\":null,\"average\":null,\"age\":null,\"old\":false,\"unlikely\":false,\"served\":false,\"type\":0,\"note\":0},"
                     "{\"enabled\":false,\"name\":\"\",\"unit\":\"\",\"digits\":2,\"value\":null,"));
    assert(!has(text, "77"));
    // Missing for 50 days: millis() has wrapped, the age goes on.
    const auto recent = readings.value.rows[0];
    constexpr uint32_t days50 = 50u * 86400u;
    readings.value.rows[0].sampledMs = 5000u - static_cast<uint32_t>(days50 * 1000ull);
    readings.value.rows[0].sampledS = 3u - days50;
    readings.value.rows[0].missing = true;
    assert(has(get("/api/v1/sensors"), "\"age\":4320000,\"old\":true"));
    readings.value.rows[0] = recent;
    for (const auto status : {fw::data::ReadStatus::Empty, fw::data::ReadStatus::Busy, fw::data::ReadStatus::ConfigChanged})
    {
        sensorStatus = status;
        const std::string none = get("/api/v1/sensors");
        assert(has(none, "Temp") && !has(none, "\"value\":0") && !has(none, "\"age\":40"));
    }
    sensorStatus = fw::data::ReadStatus::Ok;
    // The longest answer.
    readings.value.visible = readings.value.averaged = 0x3ff;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        config.sensor[i].enable = true;
        std::memset(config.sensor[i].parm, 1, sizeof(config.sensor[i].parm));
        std::memset(config.sensor[i].unit, 1, sizeof(config.sensor[i].unit));
        readings.value.rows[i] = {-1.23456789e-300, -1.23456789e-300, 5001, 0, 1, 1, 10, true};
        readings.value.rows[i].sampledS = 4; // The age gets ten digits.
        config.sensor[i].type = config.sensor_notes[i] = 255;
    }
    noInput = true; // A product without a sensor, with the rows of a full one.
    const std::string longestRows = get("/api/v1/sensors");
    noInput = false;
    assert(has(longestRows, "\"value\":-1.") && has(longestRows, "\"age\":4294967295,") && has(longestRows, "\"note\":255,\"supported\":false}]}"));

    const std::string types = get("/api/v1/sensor_types");
    assert(types.rfind("{\"types\":[{\"name\":\"\",\"unit\":\"\"},{\"name\":\"Co2\",\"unit\":\"ppm\"},{\"name\":\"CH2O\",\"unit\":\"\u00b5g/m\u00b3\"},", 0) == 0);
    assert(has(types, "{\"name\":\"Other\",\"unit\":\"\"}],\"inputs\":[{\"ports\":[2],\"kind\":\"register\",\"address\":65535,\"min\":65535,\"max\":65535,\"supported\":false},"));
    // A row whose input this firmware does not have says so, and no other one.
    config.sensor[1].port = PORT_CCS811_I2C0;
    wholeProduct = false;
    const std::string left = get("/api/v1/sensors");
    assert(left.find("\"supported\":false") != std::string::npos && left.find("\"supported\":false") == left.rfind("\"supported\":false"));
    wholeProduct = true;
    assert(!has(get("/api/v1/sensors"), "supported"));
}

void testDashboard(std::string (*get)(const std::string &path)); // in dashboard.cpp

int main()
{
    testObject();
    testNumbers();
    fw::web::registerApi(server);
    testRadio();
    testWeather();
    testSensors();
    testDashboard([](const std::string &path) { return get(path); });

    // Public on purpose. A route that changes something, sends something or
    // returns a secret needs a login and must not be added to this list.
    std::string known;
    for (const auto &route : server.routes)
        known += route.first + " ";
    assert(known == "/api/v1/dashboard /api/v1/gnss /api/v1/radio /api/v1/sensor_types /api/v1/sensors /api/v1/state /api/v1/statistics /api/v1/system /api/v1/weather ");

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
    assert(has(longest, "\\u0001\",\"version\"") && has(longest, "\"vpn\":true,\"mqtt\":true,\"bluetooth\":true,\"radio2\":"));
    const std::string wired = fw::board::profile.wired ? "true" : "false";
    assert(has(longest, (",\"modem\":true,\"battery\":true,\"log\":false,\"syslog\":true,\"log_page\":false,\"display\":false,\"wired_pins\":" + wired + ",\"free_pins\":[0,39,47],\"uarts\":3,\"i2c_buses\":2}").c_str()));
    std::strcpy(config.host_name, "my \"node\"");
    config.syslog_log_page = true;
    assert(has(get("/api/v1/system"), "\"syslog\":true,\"log_page\":true,"));

    assert(get("/api/v1/state") == "{\"commands_insecure\":false,\"igate\":false,\"digi\":false,\"wx\":false,\"tracker\":false,\"aprs_is\":false,"
                                   "\"aprs_is_rx\":false,\"aprs_is_state\":\"off\",\"vpn\":false,\"vpn_waits\":false,\"vpn_state\":\"off\",\"vpn_handshake\":null,\"vpn_overlap\":false,\"ppp\":false,"
                                   "\"ppp_state\":\"off\",\"ppp_reason\":\"\",\"ppp_retry\":null,\"mqtt\":false}");
    config.igate_en = config.digi_en = config.wx_en = config.trk_en = config.gnss_enable = true;
    feed = tunnel = modemOnline = true;
    linkState = AprsIsState::ReadOnly;
    broker = true;
    assert(has(get("/api/v1/state"), "\"tracker\":true,\"aprs_is\":false,\"aprs_is_rx\":true,\"aprs_is_state\":\"read_only\",\"vpn\":true,\"vpn_waits\":false,\"vpn_state\":\"off\",\"vpn_handshake\":null,\"vpn_overlap\":false,\"ppp\":true,\"ppp_state\":\"off\",\"ppp_reason\":\"\",\"ppp_retry\":null,\"mqtt\":true}"));
    modemNow = {"waiting", "no_sim", 420};
    assert(has(get("/api/v1/state"), "\"ppp_state\":\"waiting\",\"ppp_reason\":\"no_sim\",\"ppp_retry\":420,"));
    // The longest answer of the state fits.
    modemNow = {"stopping", "settings_changed", 600};
    vpnNow = {VpnState::NoAddress, INT32_MIN, false};
    linkState = AprsIsState::Connecting;
    const std::string longestState = get("/api/v1/state");
    assert(has(longestState, "\"ppp_reason\":\"settings_changed\",\"ppp_retry\":600,\"mqtt\":true}"));
    linkState = AprsIsState::ReadOnly;
    vpnNow = {VpnState::Off, -1, false};
    answered = false; // The tunnel is there, but its server is silent.
    assert(has(get("/api/v1/state"), "\"vpn\":false,\"vpn_waits\":true,"));
    answered = true;
    vpnNow = {VpnState::Online, 42, true};
    assert(has(get("/api/v1/state"), "\"vpn_state\":\"online\",\"vpn_handshake\":42,\"vpn_overlap\":true,"));
    for (const auto &[state, name] : {std::pair{VpnState::Waiting, "waiting"}, {VpnState::Connecting, "connecting"}, {VpnState::Offline, "offline"},
                                      {VpnState::NoAddress, "no_address"}, {VpnState::BadKey, "bad_key"}})
    {
        vpnNow = {state, -1, false};
        assert(has(get("/api/v1/state"), (std::string("\"vpn_state\":\"") + name + "\",\"vpn_handshake\":null,").c_str()));
    }
    uplink = true;
    linkState = AprsIsState::Verified;
    assert(has(get("/api/v1/state"), "\"aprs_is\":true,\"aprs_is_rx\":false,\"aprs_is_state\":\"verified\""));
    linkState = AprsIsState::NoServer;
    assert(has(get("/api/v1/state"), "\"aprs_is_state\":\"no_server\""));
    // The pages show their warning in one mode only.
    config.message_commands = fw::CommandMode::Signed;
    assert(has(get("/api/v1/state"), "{\"commands_insecure\":false,"));
    config.message_commands = fw::CommandMode::Insecure;
    assert(has(get("/api/v1/state"), "{\"commands_insecure\":true,"));
    config.message_commands = fw::CommandMode::Off;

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
