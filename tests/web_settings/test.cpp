// Runs whole requests for the settings through the real web server library, the
// guard, the API and the tables.
#include "aprs/task.h"
#include "api_device.h"
#include "api_settings.h"
#include "app/power_activity.h"
#include "app/restart.h"
#include "aprs/telemetry.h"
#include "config/factory_key.h"
#include "config/pin_uses.h"
#include "config/wiring.h"
#include "config.h"
#include "config_persistence.h"
#include "members.h"
#include "messaging/owner_acts.h"
#include "messaging/signed_at.h"
#include "network/mqtt.h"
#include "network/ntp.h"
#include "request_guard.h"
#include "secret_group.h"
#include "sensors/lifecycle.h"
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <LITTLEFS.h>
#include "storage/flash_gate.h"
#include <functional>
#include <iostream>
#include <sys/time.h>
#ifdef __SANITIZE_ADDRESS__
#include <sanitizer/asan_interface.h>
static uintptr_t factoryDraft = 0;
#endif

Configuration config;
bool settingsHeld = false;
static bool settingsBusy = false, saveWorks = true;
// In place of the last own path, because a group is a part of the configuration.
SecretLive &secretLive = reinterpret_cast<SecretLive &>(config.path[3]);
static unsigned saves = 0, sensorResets = 0;
static int32_t typeAtReset = -1;
static uint8_t asked = 0; // of the reports
void reportAgain(uint8_t reports) { asked |= reports; }
static unsigned wifiChanges = 0;
void wifiConfigApplyRequest()
{
    // The network may go away soon after this, so the change is saved before.
    assert(!settingsHeld && saves);
    ++wifiChanges;
}
bool wifiForceAP = false;
uint8_t wifiModeEffective() { return config.wifi_mode | (wifiForceAP ? WIFI_AP_FIX : 0); }
static unsigned mqttChanges = 0;
void fw::network::mqttReconnect()
{
    assert(!settingsHeld && saves);
    ++mqttChanges;
}
static unsigned gnssStarts = 0;
void gnssStartTask()
{
    // It edits the settings on its own when the receiver needs an UART that is off.
    assert(!settingsHeld && saves && config.gnss_enable);
    ++gnssStarts;
}
static unsigned clockChanges = 0;
void fw::network::applyConfiguredNtp(bool fallback)
{
    assert(!settingsHeld && saves && !fallback);
    ++clockChanges;
}
uint16_t TLM_SEQ, IGATE_TLM_SEQ, DIGI_TLM_SEQ;
static unsigned restarts = 0;
static unsigned reconnects = 0;
void wireguard_reconnect() { ++reconnects; }
bool wireguard_public_key(const char *privateKey, char (&publicKey)[45])
{
    // Stands for the curve: the first letter of the key that was asked for.
    snprintf(publicKey, sizeof(publicKey), "%.1s%s", privateKey, privateKey[0] ? "-public" : "");
    return privateKey[0];
}
static bool answered = false;
void systemRestart(const char *)
{
    // The browser has the whole answer before.
    answered = AsyncClient::output.find("{}") != std::string::npos;
    ++restarts;
}
static bool onTrial = false;
// An unsigned trial has changed the settings, and locks the saves until the owner acts.
static bool plainTrial = false, ownerActs = false;
fw::signed_at::OwnerActs::OwnerActs()
{
    assert(!ownerActs && !settingsHeld);
    ownerActs = true;
    if (std::exchange(plainTrial, false))
        config.rf.power = 5;
}
fw::signed_at::OwnerActs::~OwnerActs() { ownerActs = false; }
static void startTrial()
{
    config.rf.power = 9;
    plainTrial = true;
}
bool fw::settings::savesLocked() { return onTrial || plainTrial; }
static fw::settings::ReloadResult reloadResult = fw::settings::ReloadResult::Loaded;
fw::settings::ReloadResult fw::settings::reload()
{
    assert(!settingsHeld && ownerActs && !savesLocked());
    return reloadResult;
}
void defaultConfig(Configuration &fresh)
{
    // Never on the settings that the other tasks read.
    assert(!settingsHeld && &fresh != &config);
#ifdef __SANITIZE_ADDRESS__
    factoryDraft = reinterpret_cast<uintptr_t>(&fresh);
#endif
    fresh = {};
    fresh.tx_timeslot = 25;
    std::strcpy(fresh.http_username, "admin"); // The login of this test.
    std::strcpy(fresh.http_password, "pw");
}
static bool keyStored = false, keyStuck = false;
bool fw::signed_at::forgetKey()
{
    assert(!settingsHeld && config.tx_timeslot == 25);
    keyStored = keyStored && keyStuck;
    return !keyStuck;
}
// In place of the function of the C library.
static long clockSetTo = 0;
extern "C" int settimeofday(const timeval *now, const struct timezone *) noexcept
{
    clockSetTo = now->tv_sec;
    return 0;
}
static AsyncWebServer &server = *new AsyncWebServer(80);

void fw::power::noteStandbyActivity() {}
// What another task does just before this one gets the lock.
static std::function<void()> beforeEdit;
fw::settings::Edit::Edit() : Edit(true)
{
    if (const auto change = std::exchange(beforeEdit, nullptr))
        change();
}
fw::settings::Edit::Edit(bool) : locked_(!settingsBusy && !settingsHeld)
{
    if (locked_)
        settingsHeld = true;
}
fw::settings::Edit::~Edit()
{
    if (locked_)
        settingsHeld = false;
}
// Under the settings lock and before the first change of a row.
void fw::sensor::requestReset()
{
    assert(settingsHeld);
    ++sensorResets;
    typeAtReset = config.sensor[9].type;
}
bool fw::settings::Edit::save()
{
    assert(locked_ && settingsHeld);
#ifdef __SANITIZE_ADDRESS__
    if (factoryDraft)
    {
        // The writer may start immediately, even when the save later fails.
        assert(__asan_address_is_poisoned(reinterpret_cast<const void *>(factoryDraft)));
        factoryDraft = 0;
    }
#endif
    locked_ = settingsHeld = false;
    ++saves;
    return saveWorks;
}

bool checkBasicAuthentication(const char *hash, const char *name, const char *password)
{
    return String(hash) == String(name) + ":" + password;
}
bool checkDigestAuthentication(const char *, const char *, const char *, const char *, const char *, bool,
                               const char *, const char *, const char *) { return false; }
String requestDigestAuthentication(const char *) { return "realm=\"asyncesp\""; }
String generateDigestHash(const char *, const char *, const char *) { return ""; }

struct Answer
{
    int status;
    std::string head, body;
    bool has(const std::string &part) const { return body.find(part) != std::string::npos; }
    std::string tag() const { return body.substr(body.find("\"tag\":\"") + 7, 8); }
    // The object of one setting.
    std::string field(const std::string &key) const
    {
        const size_t at = body.find("{\"key\":\"" + key + "\"");
        assert(at != std::string::npos);
        return body.substr(at, body.find('}', at) - at + 1);
    }
};

static std::string dechunk(const std::string &text)
{
    std::string out;
    for (size_t at = 0;;)
    {
        const size_t size = std::strtoul(text.c_str() + at, nullptr, 16);
        at = text.find("\r\n", at) + 2;
        if (!size)
            return out;
        out.append(text, at, size);
        at += size + 2;
    }
}

static Answer talk(const std::string &request, size_t packet = 1436)
{
    testTime += 600000; // The wrong passwords before are forgotten.
    auto *client = new AsyncClient;
    const unsigned others = AsyncClient::alive - 1;
    AsyncClient::output.clear();
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    for (size_t at = 0; at < request.size() && AsyncClient::alive > others; at += packet)
    {
        std::vector<char> data(request.begin() + at, request.begin() + std::min(at + packet, request.size()));
        client->data(client->owner, client, data.data(), data.size());
    }
    // The library sends the rest of an answer when the client has taken a part.
    for (int i = 0; i < 50 && AsyncClient::alive > others; ++i)
        client->acknowledge();
    if (AsyncClient::alive > others)
        client->close();
    assert(!settingsHeld);
    const std::string text = AsyncClient::output;
    const size_t end = text.find("\r\n\r\n");
    assert(end != std::string::npos);
    Answer answer{std::atoi(text.c_str() + 9), text.substr(0, end), text.substr(end + 4)};
    if (answer.head.find("chunked") != std::string::npos)
    {
        answer.body = dechunk(answer.body);
        assert(answer.head.find("Cache-Control: no-store") != std::string::npos);
        std::cout << answer.body << '\n';
    }
    return answer;
}

static const std::string login = "Authorization: Basic admin:pw\r\n";

static std::string request(const std::string &line, const std::string &headers, const std::string &body = "")
{
    return line + " HTTP/1.1\r\nHost: 192.168.1.5\r\n" + headers +
           (body.empty() ? "" : "Content-Type: text/plain;charset=UTF-8\r\nContent-Length: " + std::to_string(body.size()) + "\r\n") +
           "\r\n" + body;
}
static const std::string api = "/api/v1/settings/";
static Answer get(const std::string &group) { return talk(request("GET " + api + group, login)); }
static Answer check(const std::string &group, const std::string &values)
{
    return talk(request("POST " + api + group + "/check", login, "{\"values\":" + values + "}"));
}
static Answer patch(const std::string &group, const std::string &tag, const std::string &values, size_t packet = 1436)
{
    return talk(request("PATCH " + api + group, login + "If-Match: \"" + tag + "\"\r\n", "{\"values\":" + values + "}"), packet);
}

static RadioConfig working()
{
    RadioConfig radio{};
    radio.en = true;
    radio.type = RF_SX1262;
    radio.mode = RF_MODE_LoRa;
    radio.freq = 433.775F;
    radio.bw = 125;
    radio.br = 9.7F;
    radio.sf = 12;
    radio.cr = 5;
    radio.sync = 0x12;
    radio.power = 10;
    radio.max_power = 22;
    radio.preamble = 8;
    radio.shaping = 2;
    return radio;
}

static void reset()
{
    config.rf = config.rf1 = working();
    config.rf1.freq = 144.39F;
    config.rf1.type = RF_SX1278;
    config.tx_timeslot = 2000;
    std::strcpy(config.igate_host, "a.example");
    config.aprs_port = 14580;
    config.custom_wiring = true; // The board of this test has wired pins.
    saves = 0;
}

// Each row of a list has its own path, tag and values.
static void testRows()
{
    for (auto &sensor : config.sensor)
        sensor = {};
    std::strcpy(config.sensor[9].parm, "Tenth");
    config.sensor[9].type = 6;
    sensorResets = 0;
    asked = 0;
    const Answer last = get("sensor/10");
    assert(last.field("name") == "{\"key\":\"name\",\"value\":\"Tenth\",\"max\":14}");
    assert(last.field("factor_a").find("\"advanced\":true") != std::string::npos && !get("sensor/1").has("Tenth"));
    for (const char *path : {"sensor", "sensor/", "sensor/0", "sensor/11", "sensor/-1", "sensor/1x", "sensor/ 1", "sensor/1/",
                             "sensor/99999999999999999999", "sensor/check", "radio/1", "weather/1"})
        assert(get(path).status == 404);
    assert(talk(request("GET " + api + "sensor/1", "")).status == 401 && get("sensor/1/check").status == 405);
    assert(check("sensor/10", "{\"type\":33}").field("type").find("\"issue\":\"out_of_range\"") != std::string::npos);
    assert(patch("sensor/10", last.tag(), "{\"type\":33}").status == 422 && !sensorResets && !saves);
    assert(patch("sensor/10", last.tag(), "{\"type\":8,\"unit\":\"hPa\",\"enable\":true}").has("\"saved\":true"));
    assert(config.sensor[9].type == 8 && config.sensor[9].enable && !std::strcmp(config.sensor[9].unit, "hPa"));
    assert(sensorResets == 1 && typeAtReset == 6 && !asked && !config.sensor[8].type && !config.sensor[0].type);
    assert(patch("sensor/10", last.tag(), "{\"type\":1}").status == 412 && sensorResets == 1);

    // The type decides on the unit. Only the last type has one of the user, and only at an
    // input that does not know what it measures.
    const Answer hidden = check("sensor/10", "{\"type\":20,\"unit\":\"bananas\"}");
    assert(hidden.field("unit") == "{\"key\":\"unit\",\"active\":false,\"value\":\"A\",\"max\":7}");
    config.sensor[9].port = PORT_BME280_I2C0;
    Answer now = get("sensor/10");
    assert(now.field("type").find("\"max\":31") != std::string::npos);
    assert(patch("sensor/10", now.tag(), "{\"type\":32}").status == 422);
    assert(patch("sensor/10", now.tag(), "{\"type\":32,\"input\":2,\"unit\":\"psi\"}").status == 200);
    assert(config.sensor[9].type == SENSOR_OTHER && !std::strcmp(config.sensor[9].unit, "psi"));
    now = get("sensor/10");
    assert(patch("sensor/10", now.tag(), "{\"input\":10}").status == 422 && patch("sensor/10", now.tag(), "{\"type\":14}").status == 200);
    assert(!std::strcmp(config.sensor[9].unit, "%VWC"));

    // A save of a row, also without a change, means that the user has looked at it.
    const unsigned resets = sensorResets;
    config.sensor_notes[8] = config.sensor_notes[9] = 4;
    assert(check("sensor/10", "{}").status == 200 && config.sensor_notes[9] == 4);
    assert(patch("sensor/10", get("sensor/10").tag(), "{}").has("\"saved\":true"));
    assert(!config.sensor_notes[9] && config.sensor_notes[8] == 4 && sensorResets == resets);
    // Also of a row that has kept a text that does not fit its type.
    std::strcpy(config.sensor[9].unit, "C");
    config.sensor[9].type = SENSOR_VOLTAGE;
    config.sensor_notes[9] = 4;
    const SensorInfo kept = config.sensor[9];
    const std::string tag = get("sensor/10").tag();
    assert(patch("sensor/10", tag, "{}").has("\"saved\":true") && !config.sensor_notes[9] && sensorResets == resets);
    assert(!std::memcmp(&kept, &config.sensor[9], sizeof(kept)) && get("sensor/10").tag() == tag);
    config.sensor_notes[8] = 0;
    config.sensor[9].type = 8;
    sensorResets = 1;

    std::strcpy(config.wx_mycall, "N0CALL");
    config.wx_interval = 600;
    config.wx_lon = 100.50177F;
    const Answer station = get("weather");
    // A float keeps every digit that it has, and no more.
    assert(station.field("longitude") == "{\"key\":\"longitude\",\"unit\":\"\xc2\xb0\",\"value\":100.50177,\"min\":-180,\"max\":180}");
    assert(patch("weather", station.tag(), "{\"callsign\":\"e0test\",\"via_rf2\":true}").status == 200);
    assert(!std::strcmp(config.wx_mycall, "E0TEST") && config.wx_2rf2 && asked == WeatherReport && sensorResets == 1);
    assert(patch("weather", get("weather").tag(), "{\"callsign\":\"\"}").has("\"issue\":\"missing\""));
    asked = 0;
    const Answer sources = get("weather_sources");
    assert(sources.field("co2").find("\"value\":0,\"options\":[[0],[1],") != std::string::npos);
    assert(patch("weather_sources", sources.tag(), "{\"co2\":1010,\"rain\":2}").status == 200 && asked == WeatherReport);
    assert(config.wx_sensor_ch[18] == 10 && config.wx_sensor_avg[18] && config.wx_sensor_ch[4] == 2 && !config.wx_sensor_avg[4]);
    assert(patch("weather_sources", sources.tag(), "{}").status == 412);
    // The longest answers.
    std::memset(config.sensor[0].parm, 1, sizeof(config.sensor[0].parm));
    std::memset(config.wx_comment, 1, sizeof(config.wx_comment));
    std::memset(config.igate_comment, 1, sizeof(config.igate_comment));
    std::memset(config.igate_status, 1, sizeof(config.igate_status));
    for (const char *group : {"sensor/1", "weather", "weather_sources", "igate_beacon"})
    {
        const std::string body = get(group).body;
        assert(body.substr(body.size() - 3) == "}]}");
    }
    config.sensor[0].parm[0] = config.wx_comment[0] = config.igate_comment[0] = config.igate_status[0] = 0;
    reset();
}

// Settings that are spread over the configuration, and lists of them.
static void testStations()
{
    std::strcpy(config.igate_symbol, "L&");
    config.igate_interval = 600;
    asked = 0;
    const Answer beacon = get("igate_beacon");
    assert(beacon.field("symbol") == "{\"key\":\"symbol\",\"value\":\"L&\",\"max\":2}");
    assert(patch("igate_beacon", beacon.tag(), "{\"symbol\":\"/>\",\"status\":\"hello\",\"via_rf2\":true}").status == 200);
    assert(!std::strcmp(config.igate_symbol, "/>") && !std::strcmp(config.igate_status, "hello") && config.igate_loc2rf2 && asked == IgateReports);
    assert(patch("igate_beacon", beacon.tag(), "{}").status == 412);
    assert(check("igate_beacon", "{\"use_gnss\":true}").field("latitude").find("\"active\":false") != std::string::npos);

    asked = 0;
    const Answer third = get("igate_channel/3");
    assert(third.field("sensor").find("\"options\":[[0],[1],") != std::string::npos);
    assert(patch("igate_channel/3", third.tag(), "{\"name\":\"Volt\",\"sensor\":7,\"factor_c\":-2.5}").status == 200);
    assert(!std::strcmp(config.igate_tlm_PARM[2], "Volt") && config.igate_tlm_sensor[2] == 7 && config.igate_tlm_EQNS[2][2] == -2.5F);
    assert(!config.igate_tlm_sensor[1] && !config.igate_tlm_sensor[3] && !config.igate_tlm_EQNS[3][0] && asked == IgateNames);
    assert(!get("igate_channel/2").has("Volt") && get("igate_channel/3").has("Volt"));
    assert(get("igate_channel/6").status == 404 && get("igate_channel").status == 404 && get("igate/1").status == 404);

    config.rf2inetFilter = config.inet2rfFilter = 0;
    assert(patch("rf_to_inet", get("rf_to_inet").tag(), "{\"pass_all\":true}").status == 200 && config.rf2inetFilter == 0x8000);
    assert(patch("inet_to_rf", get("inet_to_rf").tag(), "{\"pass_message\":true}").status == 200 && config.inet2rfFilter == 4);

    std::strcpy(config.digi_mycall, "N0CALL");
    asked = 0;
    assert(patch("digi", get("digi").tag(), "{\"backup\":true,\"callsign\":\"e0rpt\",\"repeat_delay\":1500}").status == 200);
    assert(config.digi_auto && !config.digi_en && !std::strcmp(config.digi_mycall, "E0RPT") && config.digi_delay == 1500 && asked == DigiReports);
    assert(patch("digi_channel/5", get("digi_channel/5").tag(), "{\"unit\":\"mA\"}").status == 200);
    assert(!std::strcmp(config.digi_tlm_UNIT[4], "mA") && !config.igate_tlm_UNIT[4][0] && asked == (DigiReports | DigiNames));
    // Nothing goes on the air for a save without a change, or for a filter.
    asked = 0;
    assert(patch("digi", get("digi").tag(), "{\"repeat_delay\":1500}").status == 200 && !asked);
    assert(patch("digi_filter", get("digi_filter").tag(), "{\"pass_position\":true}").status == 200 && config.digiFilter == 128 && !asked);
    assert(config.inet2rfFilter == 4);

    std::strcpy(config.trk_mycall, "N0CALL");
    config.trk_smartbeacon = true;
    config.trk_gps = false;
    asked = 0;
    assert(patch("tracker", get("tracker").tag(), "{\"object\":\"Car 1\",\"ask_rssi\":true}").status == 200 && asked == TrackerReports);
    assert(!std::strcmp(config.trk_item, "Car 1") && config.trk_rssi && !config.trk_snr);
    assert(check("tracker_position", "{\"use_gnss\":true}").field("interval").find("\"active\":false") != std::string::npos);
    assert(patch("tracker_channel/1", get("tracker_channel/1").tag(), "{\"sensor\":3}").status == 200 && config.trk_tlm_sensor[0] == 3);

    std::strcpy(config.tlm0_mycall, "N0CALL");
    asked = 0;
    assert(patch("telemetry", get("telemetry").tag(), "{\"interval\":9}").status == 422);
    assert(patch("telemetry", get("telemetry").tag(), "{\"interval\":60,\"names_interval\":600}").status == 200 && config.tlm0_data_interval == 60);
    assert(patch("telemetry_bit/8", get("telemetry_bit/8").tag(), "{\"state\":5,\"active_high\":true}").status == 200);
    assert(config.tml0_data_channel[12] == 5 && config.tlm0_BITS_Active == 0x80 && asked == SystemTelemetry);
    asked = 0;
    assert(patch("telemetry_number/1", get("telemetry_number/1").tag(), "{\"name\":\"Volt\"}").status == 200 && asked == SystemTelemetry);
    assert(get("telemetry_number/6").status == 404 && get("telemetry_bit/9").status == 404);
    assert(patch("inet_to_rf", get("inet_to_rf").tag(), "{\"pass_all\":true}").status == 400);
    reset();
}

static const std::string goodKey = "\"" + std::string(43, 'k') + "=\"";

// Another value that the field takes, for the try number n. Empty when there is none left.
static std::string another(JsonObjectConst field, unsigned n)
{
    const std::string key = field["key"];
    const JsonVariantConst value = field["value"];
    if (key == "allowed_ips")
        return n ? "" : "\"10.44.1.1/32\"";
    if (field["set"].is<bool>())
        return n ? "" : key == "bt_pin" || key == "sim_pin" ? "\"012345\"" : key == "private_key" || key == "preshared_key" ? goodKey : key == "aes_key" ? "\"FFEEDDCCBBAA99887766554433221100\"" : "\"Z9Z9Z9Z9\"";
    if (key == "public_key")
        return n ? "" : goodKey;
    if (key == "vpn_address" || key == "netmask" || key == "gateway")
        return n ? "" : "\"10.44.1.2\"";
    if (field["max"] == 36)
        return n ? "" : "\"0000abcd-ba2a-46c9-ae49-01b0961f68bb\"";
    if (value.is<bool>())
        return n ? "" : value.as<bool>() ? "false" : "true";
    if (value.is<const char *>())
        return n ? n == 1 && key == "server" ? "\"10.44.1.2\"" : "" : key.find("symbol") == 0 ? "\"/Z\"" : "\"Z9Z\"";
    std::vector<double> numbers;
    for (const JsonVariantConst option : field["options"].as<JsonArrayConst>())
        numbers.push_back(option[0]);
    if (numbers.empty())
        numbers = {field["min"].as<double>(), field["max"].as<double>()};
    // The number from the draft is a float.
    std::vector<std::string> texts;
    for (const double number : numbers)
        if (number != value.as<double>())
        {
            char digits[32];
            snprintf(digits, sizeof(digits), "%.9g", number);
            texts.push_back(digits);
        }
    return n < texts.size() ? texts[n] : "";
}

// Each field of each group changes its own member and nothing else.
static void testMembers()
{
    reset();
    static Configuration start, before;
    // On needs all the other values, so the test begins with it on.
    config.vpn = true;
    for (auto *text : {config.wg_local_address, config.wg_netmask_address, config.wg_gw_address})
        std::strcpy(text, "10.0.0.1");
    std::strcpy(config.wg_peer_address, "vpn");
    config.en_mqtt = true;
    std::strcpy(config.mqtt_host, "broker");
    config.en_syslog = true;
    std::strcpy(config.syslog_server, "log");
    config.gnss_channel = 4;
    std::strcpy(config.gnss_tcp_host, "10.0.0.2");
    config.gnss_tcp_port = 1;
    config.pwr_sleep_interval = 1;
    for (auto *baud : {&config.uart0_baudrate, &config.uart1_baudrate, &config.uart2_baudrate, &config.ppp_serial_baudrate})
        *baud = 9600;
    for (auto *key : {config.wg_public_key, config.wg_private_key})
        std::memset(key, 'a', 43), std::strcpy(key + 43, "=");
    // From one FSK mode to the other every other value stays good.
    config.rf.mode = config.rf1.mode = RF_MODE_GFSK;
    config.rf.bw = 156.2F;
    config.rf1.bw = 50;
    config.rf.pa = config.rf1.pa = 1;
    config.wifi_power = 44; // A save of the group moves a value below 8.
    std::strcpy(config.msg_key, "00112233445566778899AABBCCDDEEFF"); // encryption needs one
    for (SensorInfo &sensor : config.sensor)
        sensor.port = PORT_ADC, sensor.type = SENSOR_NONE, sensor.unit[0] = 0;
    fw::settings::restoreWiring(config); // Nothing is left for the switch to put back.
    start = config;
    const std::vector<Member> members = membersOf(config);
    std::string shown;
    unsigned fields = 0;
    for (const Member &member : members)
    {
        config = start;
        if (member.key == "unit")
            for (SensorInfo &sensor : config.sensor)
                sensor.type = SENSOR_OTHER; // The others have no unit of the user.
        const Answer now = get(member.path);
        assert(now.status == 200);
        JsonDocument answer;
        assert(!deserializeJson(answer, now.body));
        const JsonArrayConst list = answer["fields"];
        if (member.path != shown)
        {
            // No field of the group is missing here.
            const auto here = std::count_if(members.begin(), members.end(), [&](const Member &one) { return one.path == member.path; });
            if (size_t(here) != list.size())
                std::cerr << member.path << " has " << list.size() << " fields and " << here << " members\n";
            assert(size_t(here) == list.size());
            shown = member.path;
        }
        JsonObjectConst field;
        for (const JsonObjectConst one : list)
            if (one["key"] == member.key)
                field = one;
        assert(!field.isNull());
        before = config;
        int status = 422;
        for (unsigned n = 0; status == 422; ++n)
        {
            const std::string value = another(field, n);
            if (value.empty())
                break;
            status = patch(member.path, now.tag(), "{\"" + member.key + "\":" + value + "}").status;
        }
        bool own = false, other = false;
        for (size_t i = 0; i < sizeof(config); ++i)
        {
            const uint8_t *at = reinterpret_cast<const uint8_t *>(&config) + i;
            uint8_t changed = *at ^ reinterpret_cast<const uint8_t *>(&before)[i];
            if (!changed)
                continue;
            uint8_t allowed = 0;
            for (const Member::Part &part : member.parts)
            {
                const ptrdiff_t offset = at - static_cast<const uint8_t *>(part.at);
                if (offset >= 0 && offset < ptrdiff_t(part.size))
                    allowed = member.bits ? member.bits >> (8 * offset) : 0xff;
            }
            own |= changed & allowed;
            other |= changed & ~allowed;
        }
        if (status != 200 || !own || other)
            std::cerr << member.path << ' ' << member.key << ": status " << status << (own ? "" : ", not stored") << (other ? ", stored elsewhere" : "") << '\n';
        assert(status == 200 && own && !other);
        ++fields;
    }
    std::cerr << fields << " settings reach their members\n";
    config = start;
    reset();
}

// Reading needs a login as well, and no refused request changes anything.
static void testLogin()
{
    const std::string body = "{\"values\":{\"power\":5}}", tag = get("radio").tag(), match = "If-Match: \"" + tag + "\"\r\n";
    for (const char *group : {"radio", "radio2", "transmit", "server", "weather", "weather_sources", "sensor/1", "igate", "igate_beacon",
                              "igate_channel/1", "rf_to_inet", "inet_to_rf", "digi", "digi_beacon", "digi_channel/1",
                              "digi_filter", "tracker", "tracker_position", "tracker_channel/1", "telemetry",
                              "telemetry_number/1", "telemetry_bit/8", "wifi", "wifi_station/1", "wifi_own", "bluetooth", "vpn", "mqtt", "mqtt_topics", "syslog",
                              "gnss", "wiring", "radio_pins", "radio2_pins", "uart/3", "i2c/2", "commands", "message", "tnc", "modbus", "modem",
                              "device", "web_login", "web", "clock", "own_path/4", "power", "wait", "log", "display", "display_filter", "none"})
        for (const std::string &headers : {std::string(), std::string("Authorization: Basic admin:no\r\n")})
        {
            assert(talk(request("GET " + api + group, headers)).status == 401);
            assert(talk(request("POST " + api + group + "/check", headers, body)).status == 401);
            assert(talk(request("PATCH " + api + group, headers + match, body)).status == 401);
        }
    const std::string other = "Origin: http://evil.example\r\n";
    assert(talk(request("PATCH " + api + "radio", login + match + other, body)).status == 403);
    assert(talk(request("POST " + api + "radio/check", login + other, body)).status == 403);
    assert(config.rf.power == 10 && !saves);
}

static void testRead()
{
    const Answer first = get("radio"), second = get("radio2");
    assert(first.status == 200 && first.tag() != second.tag());
    assert(first.field("freq") == "{\"key\":\"freq\",\"unit\":\"MHz\",\"value\":433.775,\"min\":150,\"max\":960}");
    assert(first.field("sf") == "{\"key\":\"sf\",\"value\":12,\"min\":5,\"max\":12,\"step\":1}");
    assert(first.field("sync") == "{\"key\":\"sync\",\"advanced\":true,\"hex\":true,\"value\":18,\"min\":0,\"max\":255,\"step\":1}");
    assert(first.field("enable") == "{\"key\":\"enable\",\"value\":true}");
    assert(first.field("bitrate").find("\"active\":false") != std::string::npos);
    assert(second.field("power").find("\"options\":[[2],[3],") != std::string::npos && !second.has("[18]"));
    assert(second.field("chip").find("\"drives\":true") != std::string::npos && second.has("[9,\"SX1278\"]"));
    assert(get("server").field("server") == "{\"key\":\"server\",\"value\":\"a.example\",\"max\":19}");
    assert(get("transmit").has("\"value\":2000"));
    // Every group, for the check of the keys.
    for (const char *group : {"weather", "weather_sources", "sensor/1", "igate", "igate_beacon", "igate_channel/1", "rf_to_inet", "digi", "digi_beacon", "tracker",
                              "tracker_position", "telemetry", "telemetry_number/5", "telemetry_bit/1", "wifi", "wifi_station/5", "wifi_own", "bluetooth", "vpn", "mqtt", "mqtt_topics", "syslog",
                              "gnss", "wiring", "radio_pins", "radio2_pins", "uart/3", "i2c/2", "commands", "message", "tnc", "modbus", "modem",
                              "device", "web_login", "web", "clock", "own_path/4", "power", "wait", "log", "display", "display_filter"})
        assert(get(group).status == 200);
    for (const char *path : {"none", "radio/none", "radio/check/more", "", "radi", "radio2x"})
        assert(get(path).status == 404);
    assert(get("radio/check").status == 405);
    assert(talk(request("POST " + api + "radio", login, "{}")).status == 405);
    settingsBusy = true;
    const Answer busy = get("radio");
    assert(busy.status == 503 && busy.head.find("Retry-After: 1") != std::string::npos);
    settingsBusy = false;

    // The longest answers: every byte of a text escaped, every chip and mode.
    std::memset(config.igate_host, 1, sizeof(config.igate_host));
    assert(get("server").has("\\u0001\",\"max\":19}"));
    for (int type = 0; type <= RF_SX1282; ++type)
        for (int mode = 0; mode <= 5; ++mode)
        {
            config.rf.type = type;
            config.rf.mode = mode;
            config.rf.freq_offset = -999999;
            const std::string body = get("radio").body;
            assert(body.substr(body.size() - 3) == "}]}");
        }
    reset();
}

static void testCheck()
{
    config.rf.power = 19;
    const Answer answer = check("radio", "{\"chip\":9}");
    assert(answer.status == 200 && answer.field("chip").find("\"value\":9") != std::string::npos);
    assert(answer.field("power").find("\"issue\":\"not_an_option\",\"value\":19,") != std::string::npos);
    assert(answer.field("rx_boost").find("\"active\":false") != std::string::npos);
    assert(check("radio", "{\"mode\":2}").field("bandwidth").find("\"issue\":\"not_an_option\",\"value\":125,") != std::string::npos);
    assert(config.rf.type == RF_SX1262 && config.rf.mode == RF_MODE_LoRa && !saves);
    reset();
}

static void testStore()
{
    for (const size_t packet : {1u, 7u, 1436u})
    {
        reset();
        const Answer before = get("radio");
        const Answer answer = patch("radio", before.tag(), "{\"power\":-5,\"freq\":434.1,\"cad\":true}", packet);
        assert(answer.status == 200 && answer.has("\"saved\":true"));
        assert(config.rf.power == -5 && config.rf.freq == 434.1F && config.rf.cad && saves == 1);
        assert(config.rf1.power == 10);
        assert(answer.tag() != before.tag() && answer.tag() == get("radio").tag());
        // The old tag is not good for a second change, and the answer shows the first.
        const Answer late = patch("radio", before.tag(), "{\"power\":1}");
        assert(late.status == 412 && late.has("\"error\"") && late.tag() == answer.tag());
        assert(late.field("power").find("\"value\":-5") != std::string::npos && config.rf.power == -5 && saves == 1);
    }
    reset();
    // The pins belong to another page and may change in between.
    const std::string tag = get("radio2").tag();
    config.rf1.nss_gpio = 42;
    assert(patch("radio2", tag, "{\"power\":17}").status == 200);
    assert(config.rf1.power == 17 && config.rf1.nss_gpio == 42);

    // A lost save is told, and the radio works with the values all the same.
    saveWorks = false;
    assert(patch("radio", get("radio").tag(), "{\"power\":4}").has("\"saved\":false"));
    assert(config.rf.power == 4);
    saveWorks = true;

    reset();
    assert(patch("transmit", get("transmit").tag(), "{\"tx_timeslot\":500}").status == 200 && config.tx_timeslot == 500);
    assert(patch("transmit", get("transmit").tag(), "{\"tx_timeslot\":60001}").status == 422 && config.tx_timeslot == 500);
    // AIS does not touch the server by itself.
    assert(patch("radio", get("radio").tag(), "{\"mode\":3,\"bandwidth\":14.6,\"freq\":161.975}").status == 200);
    assert(!std::strcmp(config.igate_host, "a.example") && config.aprs_port == 14580);
    std::strcpy(config.igate_mycall, "N0CALL");
    assert(patch("server", get("server").tag(), "{\"server\":\" aprs.nakhonthai.net \",\"port\":24580}").status == 200);
    assert(patch("server", get("server").tag(), "{\"server\":\" aprs.nakhonthai.netx \"}").status == 422);
    assert(!std::strcmp(config.igate_host, "aprs.nakhonthai.net") && config.aprs_port == 24580);
    assert(!std::strcmp(config.igate_mycall, "N0CALL"));
    reset();
}

static void testRefused()
{
    Configuration &now = config;
    const RadioConfig before = now.rf;
    const auto unchanged = [&] { return !std::memcmp(&before, &now.rf, sizeof(before)) && !saves; };
    const std::string tag = get("radio").tag();
    // One bad value stores none of them.
    for (const char *values : {"{\"freq\":434,\"power\":23}", "{\"freq\":434,\"sf\":261}", "{\"freq\":434,\"sf\":9.5}",
                               "{\"freq\":434,\"cad\":1}", "{\"freq\":434,\"power\":null}", "{\"freq\":434,\"power\":\"5\"}",
                               "{\"freq\":434,\"mode\":4}", "{\"freq\":1e99}", "{\"freq\":434,\"bandwidth\":15}"})
    {
        const Answer answer = patch("radio", tag, values);
        assert(answer.status == 422 && answer.has("\"issue\"") && answer.has("\"error\"") && unchanged());
        assert(answer.tag() == tag);
    }
    for (const char *values : {"{\"none\":1}", "{\"freq\":[1]}", "[1]", "1", "{\"freq\":434"})
        assert(patch("radio", tag, values).status == 400 && unchanged());
    assert(talk(request("PATCH " + api + "radio", login, "{\"values\":{\"freq\":434}}")).status == 428 && unchanged());
    assert(talk(request("PATCH " + api + "radio", login + "If-Match: \"" + tag + "\"\r\n")).status == 400 && unchanged());
    const std::string big = "{\"values\":{\"freq\":434}," + std::string(3000, ' ') + "\"x\":1}";
    assert(talk(request("PATCH " + api + "radio", login + "If-Match: \"" + tag + "\"\r\n", big)).status == 413 && unchanged());


    // What an old version stored stays until the user changes it.
    config.rf1.power = 19;
    const Answer old = get("radio2");
    assert(old.field("power").find("\"issue\":\"not_an_option\",\"value\":19,") != std::string::npos);
    const Answer other = patch("radio2", old.tag(), "{\"freq\":144.41}");
    assert(other.status == 200 && config.rf1.freq == 144.41F && config.rf1.power == 19);
    assert(other.field("power").find("\"issue\":\"not_an_option\",\"value\":19,") != std::string::npos);
    reset();
}

// Sends the bytes and keeps the connection.
static AsyncClient *hold(const std::string &text)
{
    auto *client = new AsyncClient;
    AsyncServer::last->accept(AsyncServer::last->owner, client);
    std::vector<char> data(text.begin(), text.end());
    client->data(client->owner, client, data.data(), data.size());
    return client;
}

// One body at a time. A client that stops in the middle does not keep the place.
static void testOneBody()
{
    const std::string values = "{\"values\":{\"power\":5}}", whole = request("POST " + api + "radio/check", login, values);
    AsyncClient *slow = hold(whole.substr(0, whole.size() - 5));
    assert(check("radio", "{}").status == 503);
    assert(get("radio").status == 200);
    slow->close();
    assert(check("radio", "{}").status == 200);

    // Neither does one that has its answer, whatever the answer is, or one whose
    // body is too long anyway.
    const std::string match = login + "If-Match: \"" + get("radio").tag() + "\"\r\n";
    const std::string tooLong = request("POST " + api + "radio/check", login, std::string(3000, ' '));
    for (const std::string &text :
         {whole, request("POST " + api + "none/check", login, values), request("POST " + api + "radio", login, values),
          request("PATCH " + api + "radio", login, values), request("PATCH " + api + "radio", match, values),
          request("PATCH " + api + "radio", match, "{\"values\":{\"power\":99}}"), tooLong.substr(0, tooLong.size() - 9)})
    {
        AsyncClient *client = hold(text);
        assert(check("radio", "{}").status == 200);
        client->close();
    }
    settingsBusy = true;
    AsyncClient *client = hold(whole);
    settingsBusy = false;
    assert(check("radio", "{}").status == 200);
    client->close();

    // More bytes than announced do not get into the memory of the body.
    std::string more = whole;
    more.replace(more.find("Content-Length: ") + 16, 2, "4");
    hold(more)->close();
    assert(check("radio", "{}").status == 200);
    reset();
}

// Another task changes the group after the tag was compared for the first time.
static void testChangedMeanwhile()
{
    const std::string tag = get("radio").tag();
    beforeEdit = [] { config.rf.power = 7; };
    const Answer answer = patch("radio", tag, "{\"freq\":434.1}");
    assert(answer.status == 412 && answer.field("power").find("\"value\":7") != std::string::npos);
    assert(config.rf.freq == 433.775F && config.rf.power == 7 && !saves);
    reset();
}

static const fw::settings::Field secretFields[] = {
    {"password", nullptr, fw::settings::Kind::Secret, 0, 0, 0, SETTINGS_MEMBER(SecretLive, password)},
    {"name", nullptr, fw::settings::Kind::Text, 0, 0, 0, SETTINGS_MEMBER(SecretLive, name)}};
const fw::settings::Group secretGroup = {secretFields, 2, sizeof(SecretLive)};

// A secret goes only into the device. The page learns whether there is one.
// A stranger has settings on trial. The owner saves all the same, and never what is on trial.
static void testOwner()
{
    reset();
    config.rf.power = 5;
    startTrial();
    const unsigned before = saves;
    const Answer beacon = get("digi_beacon");
    assert(plainTrial && check("digi_beacon", "{}").status == 200 && plainTrial); // To read ends nothing.
    assert(patch("digi_beacon", beacon.tag(), "{\"interval\":700}").status == 200);
    assert(!plainTrial && !ownerActs && saves == before + 1 && config.digi_interval == 700 && config.rf.power == 5);
    // The page shows the values of the stranger: it gets the old ones, and stores nothing.
    startTrial();
    const Answer radio = get("radio"), answer = patch("radio", radio.tag(), "{\"sf\":9}");
    assert(answer.status == 412 && answer.field("power").find("\"value\":5") != std::string::npos && !plainTrial && saves == before + 1);
    assert(patch("radio", answer.tag(), "{}").status == 200 && saves == before + 2 && config.rf.power == 5);
    reset();
}

static void testSecretField()
{
    const std::string set = "{\"key\":\"password\",\"set\":true,\"max\":15}", none = "{\"key\":\"password\",\"set\":false,\"max\":15}";
    assert(get("secret").field("password") == none);
    std::strcpy(secretLive.password, "hunter2");
    const auto hidden = [&](const Answer &answer, int status, const std::string &field) {
        assert(answer.status == status && answer.field("password") == field);
        assert(!answer.has("hunter") && answer.head.find("hunter") == std::string::npos);
    };
    const std::string tag = get("secret").tag();
    hidden(get("secret"), 200, set);
    hidden(check("secret", "{\"password\":\"hunter3\"}"), 200, set);
    hidden(patch("secret", tag, "{\"password\":\"hunter4 is much too long\"}"), 422,
           "{\"key\":\"password\",\"issue\":\"too_long\",\"set\":true,\"max\":15}");
    hidden(patch("secret", "0", "{\"password\":\"hunter3\"}"), 412, set);
    // Another field leaves it alone, and only an empty text clears it.
    hidden(patch("secret", tag, "{\"name\":\"x\"}"), 200, set);
    assert(!std::strcmp(secretLive.password, "hunter2"));
    // The tag says when somebody else has changed it, and an open page does not replace that.
    const std::string open = get("secret").tag();
    std::strcpy(secretLive.password, "hunter9");
    assert(get("secret").tag() != open);
    hidden(patch("secret", open, "{\"password\":\"hunter5\"}"), 412, set);
    assert(!std::strcmp(secretLive.password, "hunter9"));
    hidden(patch("secret", get("secret").tag(), "{\"name\":\"y\"}"), 200, set);
    assert(!std::strcmp(secretLive.password, "hunter9") && !std::strcmp(secretLive.name, "y"));
    hidden(patch("secret", get("secret").tag(), "{\"password\":\"hunter3\"}"), 200, set);
    assert(!std::strcmp(secretLive.password, "hunter3"));
    hidden(patch("secret", get("secret").tag(), "{\"password\":\"\"}"), 200, none);
    assert(!secretLive.password[0]);
    assert(talk(request("GET " + api + "secret", "")).status == 401);
}

// The networks, and what a change of them starts.
static void testWifi()
{
    std::strcpy(config.wifi_ap_ssid, "Own");
    std::strcpy(config.wifi_ap_pass, "hunter22");
    std::strcpy(config.wifi_sta[1].wifi_ssid, "Shack");
    std::strcpy(config.wifi_sta[1].wifi_pass, "hunter23");
    config.wifi_mode = WIFI_AP_FIX;
    config.wifi_power = 44;
    config.bt_pin = 1234;
    saves = wifiChanges = 0;
    for (const char *group : {"wifi_own", "wifi_station/2", "bluetooth"})
        for (const Answer &answer : {get(group), check(group, "{}"), patch(group, get(group).tag(), "{}"), patch(group, "0", "{}")})
            assert(answer.has("\"set\":true") && !answer.has("hunter") && !answer.has("1234"));
    assert(!wifiChanges);

    assert(patch("wifi", get("wifi").tag(), "{\"enable\":true,\"wifi_power\":78}").status == 200);
    assert(config.wifi_mode == WIFI_AP_STA_FIX && config.wifi_power == 78 && wifiChanges == 1);
    assert(patch("wifi", get("wifi").tag(), "{\"wifi_power\":77}").status == 422 && wifiChanges == 1);
    assert(patch("wifi", get("wifi").tag(), "{\"wifi_power\":-100}").status == 422 && config.wifi_power == 78);
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"bt_power\":100}").status == 422);
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"bt_power\":8}").status == 422);
    assert(patch("wifi_own", get("wifi_own").tag(), "{\"enable\":false}").status == 200 && config.wifi_mode == WIFI_STA_FIX && wifiChanges == 2);
    assert(!std::strcmp(config.wifi_ap_pass, "hunter22") && !std::strcmp(config.wifi_ap_ssid, "Own"));
    // Open although it is off: said only while the value in the answer is off.
    assert(!get("wifi_own").has("\"used\""));
    config.wifi_mode = WIFI_AP_STA_FIX;
    assert(!check("wifi_own", "{\"enable\":false}").has("\"used\""));
    assert(!patch("wifi_own", get("wifi_own").tag(), "{\"enable\":false}").has("\"used\"") && config.wifi_mode == WIFI_STA_FIX);
    wifiChanges = 2;
    wifiForceAP = true;
    assert(get("wifi_own").field("enable") == "{\"key\":\"enable\",\"value\":false,\"used\":\"power_on\"}");
    assert(!check("wifi_own", "{\"enable\":true}").has("\"used\"") && !get("wifi").has("\"used\""));
    wifiForceAP = false;
    // The driver would not start a network like these.
    assert(patch("wifi_own", get("wifi_own").tag(), "{\"wifi_password\":\"short\"}").has("\"issue\":\"too_short\""));
    assert(patch("wifi_own", get("wifi_own").tag(), "{\"network\":\"\"}").has("\"issue\":\"missing\""));
    assert(patch("wifi_own", get("wifi_own").tag(), "{\"wifi_password\":\"\"}").status == 200 && !config.wifi_ap_pass[0]);
    assert(patch("wifi_station/2", get("wifi_station/2").tag(), "{\"network\":\"Club\"}").status == 200 && wifiChanges == 4);
    assert(!std::strcmp(config.wifi_sta[1].wifi_ssid, "Club") && !std::strcmp(config.wifi_sta[1].wifi_pass, "hunter23") && !config.wifi_sta[0].wifi_ssid[0]);
    // A change that could not be saved is in use all the same.
    saveWorks = false;
    assert(patch("wifi", get("wifi").tag(), "{\"wifi_power\":8}").has("\"saved\":false") && wifiChanges == 5);
    saveWorks = true;

    // The older page offered -1 dBm, which the driver refuses. Such a saved value shows
    // as the power that the radio uses, and does not keep the other fields from a save.
    config.wifi_power = -4;
    assert(get("wifi").field("wifi_power").find("\"value\":8,") != std::string::npos);
    assert(patch("wifi", get("wifi").tag(), "{\"enable\":false}").status == 200 && !(config.wifi_mode & WIFI_STA_FIX));
    assert(config.wifi_power == 8 && wifiChanges == 6);
    assert(patch("wifi", get("wifi").tag(), "{\"wifi_power\":-4}").status == 422 && config.wifi_power == 8);
    wifiChanges = 5;

    assert(get("bluetooth").field("bt_pin") == "{\"key\":\"bt_pin\",\"set\":true,\"max\":6}");
    for (const char *pin : {"12345", "1234567", "12345a", "-12345"})
        assert(patch("bluetooth", get("bluetooth").tag(), std::string("{\"bt_pin\":\"") + pin + "\"}").status == 422 && config.bt_pin == 1234);
    config.bt_pin = 4000000000u; // from an AT command
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"enable\":true}").status == 200 && config.bt_pin == 4000000000u);
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"bt_pin\":\"001234\"}").status == 200 && config.bt_pin == 1234);
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"bt_pin\":null}").status == 200 && !config.bt_pin && wifiChanges == 5);
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"bt_send\":\"0000abcd\"}").has("\"issue\":\"too_short\""));
    assert(patch("bluetooth", get("bluetooth").tag(), "{\"bt_pin\":\"12345\"}").has("\"issue\":\"too_short\""));
    assert(patch("modem", get("modem").tag(), "{\"sim_pin\":\"123\"}").has("\"issue\":\"too_short\""));
    reset();
}

// The network library stops the device over and over with a VPN that has no good key.
static void testVpn()
{
    config = {};
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    config.wg_port = 51820;
    const auto send = [](const std::string &values) { return patch("vpn", get("vpn").tag(), values); };
    const Answer empty = send("{\"enable\":true}");
    assert(empty.status == 422 && !config.vpn);
    for (const char *key : {"server", "vpn_address", "netmask", "gateway", "public_key"})
        assert(empty.field(key).find("\"issue\":\"missing\"") != std::string::npos);
    assert(empty.field("private_key") == "{\"key\":\"private_key\",\"issue\":\"missing\",\"set\":false,\"max\":44}");
    for (const char *address : {"1.2.3", "1.2.3.4.5", "1.2.3.256", "1.2.3.", "1..2.3", "vpn", "1.2.3.4 ", "010.2.3.4", "1.2.3.0004", "1.2.3.a"})
        assert(send(std::string("{\"vpn_address\":\"") + address + "\"}").has("\"issue\":\"bad_address\""));
    for (const std::string &key : {std::string(44, 'a'), std::string(42, 'a') + "=", std::string(42, 'a') + "!=", std::string("hunter2")})
        assert(send("{\"private_key\":\"" + key + "\"}").has("\"issue\":\"bad_key\"") && !config.wg_private_key[0]);
    const std::string rest = "\"server\":\"vpn\",\"vpn_address\":\"10.44.1.2\",\"netmask\":\"255.255.255.0\",\"gateway\":\"10.44.1.1\",\"public_key\":" + goodKey;
    assert(send("{\"enable\":true," + rest + "}").status == 422 && !config.vpn);
    const Answer done = send("{\"enable\":true," + rest + ",\"private_key\":" + goodKey + "}");
    assert(done.status == 200 && config.vpn && std::strlen(config.wg_private_key) == 44);
    assert(done.field("private_key") == "{\"key\":\"private_key\",\"set\":true,\"max\":44}");
    // A preshared key and a network of the server are not needed. A new device has neither.
    assert(done.field("preshared_key") == "{\"key\":\"preshared_key\",\"set\":false,\"max\":44}" && !config.wg_allowed_ips[0] && !config.wg_keepalive);
    assert(send("{\"preshared_key\":\"hunter2\"}").has("\"issue\":\"bad_key\"") && !config.wg_preshared_key[0]);
    const Answer more = send("{\"preshared_key\":" + goodKey + ",\"keepalive\":25,\"allowed_ips\":\"10.66.0.1/32\"}");
    assert(more.status == 200 && std::strlen(config.wg_preshared_key) == 44 && config.wg_keepalive == 25);
    assert(std::string(config.wg_allowed_ips) == "10.66.0.1/32" && !config.wg_mtu);
    assert(send("{\"mtu\":1280}").status == 200 && config.wg_mtu == 1280);
    assert(send("{\"mtu\":1421}").status == 422 && send("{\"mtu\":0}").status == 200 && !config.wg_mtu);
    assert(more.field("preshared_key") == "{\"key\":\"preshared_key\",\"set\":true,\"max\":44}");
    for (const char *network : {"10.66.0.1", "10.66.0.1/", "10.66.0.1/33", "10.66.0.1/08", "10.66.0.256/32", "vpn/24", "10.66.0.1/32,::/0", "10.66.0.1/32 "})
        assert(send(std::string("{\"allowed_ips\":\"") + network + "\"}").has("\"issue\":\"bad_address\""));
    for (const char *network : {"0.0.0.0/0", "10.66.0.0/24", "255.255.255.255/32", ""})
        assert(send(std::string("{\"allowed_ips\":\"") + network + "\"}").status == 200);
    assert(send("{\"keepalive\":65536}").status == 422 && send("{\"preshared_key\":\"\"}").status == 200 && !config.wg_preshared_key[0]);
    // Nothing that is needed can be taken away while it is on.
    assert(send("{\"private_key\":\"\"}").status == 422 && send("{\"enable\":false,\"private_key\":null}").status == 200 && !config.wg_private_key[0]);

    // Reconnect is for who is logged in.
    assert(talk(request("POST /api/v1/device/vpn", "")).status == 401 && !reconnects);
    assert(talk(request("POST /api/v1/device/vpn", login)).status == 200 && reconnects == 1);

    // The own public key, of the private key in use. The private one is never told.
    assert(talk(request("GET /api/v1/device/vpn", "")).status == 401);
    assert(talk(request("GET /api/v1/device/vpn", login)).body == "{\"public_key\":\"\"}");
    strcpy(config.wg_private_key, "kPrivate");
    assert(talk(request("GET /api/v1/device/vpn", login)).body == "{\"public_key\":\"k-public\"}");
    config.wg_private_key[0] = 0;

    const std::string path = "/api/v1/device/id";
    assert(talk(request("GET " + path, "")).status == 401);
    assert(talk(request("GET " + path, login)).body == "{\"id\":\"0ABC0001FE7F\"}");
    const std::string network = "/api/v1/device/network";
    WiFi.ssid = std::string(31, '\1') + "\"";
    assert(talk(request("GET " + network, "")).status == 401 && talk(request("GET " + network, login)).body.size() == 13 + 31 * 6);
    WiFi.ssid.clear();
    assert(talk(request("GET " + network, login)).body == "{\"ssid\":\"\"}");
    reset();
}

static void testMessage()
{
    config = {};
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    config.msg_interval = 30;
    const auto send = [](const std::string &values) { return patch("message", get("message").tag(), values); };
    // A whole call sign, with or without the SSID.
    for (const char *good : {"n0c", "n0call", "n0call-1", "N0CALL-15", "N0CALL-D", "N0CALLXYZ"})
    {
        assert(send(std::string("{\"message_call\":\"") + good + "\"}").status == 200);
        assert(!strcasecmp(config.msg_mycall, good) && !std::strpbrk(config.msg_mycall, "ncalxyz"));
    }
    for (const char *bad : {"", "-1", "N0", "N0-12", "N0CALL-", "N0CALL--1", "N0-CALL", "N0CALL-1-2", "N0CALL-123", "N0CALL-1 ", "N0 CALL", "N0CALLX-15"})
        assert(send(std::string("{\"message_call\":\"") + bad + "\"}").status == 422 && !std::strcmp(config.msg_mycall, "N0CALLXYZ"));

    // The key of a new device is in the public source. The page hears that it is in use, and no more.
    const std::string factory = fw::messages::factoryKey;
    const auto flagged = [&](const Answer &answer) {
        assert(answer.status == 200 && answer.body.find("8EC8") == std::string::npos && answer.body.find("8ec8") == std::string::npos);
        return answer.field("aes_key") == "{\"key\":\"aes_key\",\"set\":true,\"factory\":true,\"max\":32}";
    };
    std::string lower = factory;
    for (char &c : lower)
        c = std::tolower(c);
    for (const std::string &same : {factory, lower})
    {
        assert(flagged(send("{\"aes_key\":\"" + same + "\"}")) && same == config.msg_key && flagged(get("message")));
        // Known before the switch is saved. It is no reason to refuse.
        assert(flagged(check("message", "{\"encrypt\":true}")) && flagged(send("{\"encrypt\":true}")) && config.msg_encrypt && same == config.msg_key);
        assert(!flagged(check("message", "{\"aes_key\":\"" + factory.substr(1) + "0\"}")) && !flagged(send("{\"aes_key\":\"0" + factory.substr(1) + "\"}")));
        assert(!flagged(send("{\"encrypt\":false,\"aes_key\":\"\"}")) && !config.msg_key[0] && !flagged(get("message")));
    }

    const std::string key = "0123456789abcdefABCDEF0123456789";
    assert(send("{\"encrypt\":true}").field("aes_key") == "{\"key\":\"aes_key\",\"issue\":\"missing\",\"set\":false,\"max\":32}" && !config.msg_encrypt);
    assert(send("{\"aes_key\":\"" + key.substr(1) + "\"}").has("\"issue\":\"too_short\""));
    assert(send("{\"aes_key\":\"" + key + "0\"}").has("\"issue\":\"too_long\""));
    assert(send("{\"aes_key\":\"g" + key.substr(1) + "\"}").has("\"issue\":\"bad_text\"") && !config.msg_key[0]);
    const Answer done = send("{\"encrypt\":true,\"aes_key\":\"" + key + "\"}");
    assert(done.status == 200 && config.msg_encrypt && config.msg_key == key && !done.has(key));
    assert(send("{\"aes_key\":null}").status == 422 && send("{\"retries\":100}").status == 422 && send("{\"ack_timeout\":0}").status == 422);
    reset();
}

static void testMqtt()
{
    std::strcpy(config.mqtt_pass, "hunter2");
    config.mqtt_host[0] = 0;
    config.en_mqtt = false;
    config.mqtt_topic_flag = 1 << 4 | 2;
    saves = mqttChanges = 0;
    assert(get("mqtt").has("\"set\":true") && !get("mqtt").has("hunter"));
    assert(patch("mqtt", get("mqtt").tag(), "{\"enable\":true}").field("server").find("\"issue\":\"missing\"") != std::string::npos && !mqttChanges);
    assert(patch("mqtt", get("mqtt").tag(), "{\"enable\":true,\"server\":\"broker\",\"port\":1883}").status == 200 && config.en_mqtt && mqttChanges == 1);
    assert(!std::strcmp(config.mqtt_pass, "hunter2"));
    assert(patch("mqtt_topics", get("mqtt_topics").tag(), "{\"mqtt_packets\":true,\"mqtt_weather\":false,\"topic\":\"/a\"}").status == 200);
    assert(config.mqtt_topic_flag == (1 << 4 | 1) && mqttChanges == 2);

    // The log goes on only with a server.
    config.en_syslog = false;
    config.syslog_server[0] = 0;
    config.syslog_port = 514;
    config.syslog_level = 3;
    assert(patch("syslog", get("syslog").tag(), "{\"enable\":true}").field("server").find("\"issue\":\"missing\"") != std::string::npos && !config.en_syslog);
    assert(patch("syslog", get("syslog").tag(), "{\"level\":4}").status == 422 && config.syslog_level == 3);
    assert(patch("syslog", get("syslog").tag(), "{\"enable\":true,\"server\":\" log.lan \",\"level\":1}").status == 200);
    assert(config.en_syslog && config.syslog_level == 1 && !std::strcmp(config.syslog_server, "log.lan"));
    reset();
}

static void testHardware()
{
    reset();
    const auto set = [](const char *group, const char *values) { return patch(group, get(group).tag(), values); };
    // The pins of the board. A pin of the headers is free.
    const auto refused = [&](const char *group, const char *key, const char *values) {
        const Answer answer = set(group, values);
        return answer.status == 422 && answer.field(key).find("\"fixed\":true,\"issue\":\"fixed_pin\"") != std::string::npos;
    };
    assert(!get("radio_pins").has("fixed"));
    fw::settings::restoreWiring(config);
    config.custom_wiring = false;
    for (const char *path : {"radio_pins", "uart/2", "i2c/2"})
        assert(get(path).has("\"fixed\":true"));
    for (const char *path : {"radio2_pins", "uart/1", "uart/3", "i2c/1", "power", "radio"})
        assert(!get(path).has("\"fixed\":true"));
    assert(refused("radio_pins", "cs_pin", "{\"cs_pin\":5}") && refused("uart/2", "rx_pin", "{\"rx_pin\":-1}") &&
           refused("i2c/2", "scl_pin", "{\"scl_pin\":23}") && !saves && !fw::settings::wiredOtherwise(config));
    assert(set("radio_pins", "{\"cs_pin\":18}").status == 200 && refused("radio_pins", "tx_switch_pin", "{\"tx_switch_pin\":4}"));
    assert(set("i2c/1", "{\"sda_pin\":15}").status == 200 && config.i2c_sda_pin == 15);
    // Who else has a pin, for the values on the page. A port that is off has none.
    const auto check = [](const char *group, const char *values) {
        return talk(request("POST " + api + group + "/check", login, "{\"values\":" + std::string(values) + "}"));
    };
    const auto also = [](const Answer &answer, const char *key, const char *user) {
        return answer.status == 200 && answer.field(key).find("\"also\":\"" + std::string(user) + "\"") != std::string::npos;
    };
    config.rf.en = true;
    config.rf1.en = config.modbus_enable = config.ppp_enable = config.i2c_enable = false;
    config.uart0_enable = config.uart1_enable = config.uart2_enable = false;
    config.i2c1_enable = true;
    config.pwr_gpio = -1;
    assert(!check("uart/3", "{\"rx_pin\":18}").has("also"));
    assert(also(check("uart/3", "{\"enable\":true,\"rx_pin\":18}"), "rx_pin", "radio_pins/1"));
    assert(also(check("uart/3", "{\"enable\":true,\"rx_pin\":13,\"tx_pin\":13}"), "tx_pin", "uart/3"));
    assert(also(check("uart/3", "{\"enable\":true,\"tx_pin\":22}"), "tx_pin", "i2c/2"));
    assert(also(check("power", "{\"power_pin\":35}"), "power_pin", "board/1")); // The interrupt of the PMU
    assert(also(check("power", "{\"power_pin\":32}"), "power_pin", "board/1"));  // Not on a header
    assert(!check("power", "{\"power_pin\":25}").has("also") && !check("power", "{\"power_pin\":-1}").has("also"));
    // The pins that the board has for a part are right for it, and only for it.
    assert(!get("radio_pins").has("also") && !get("i2c/2").has("also") && !check("radio_pins", "{\"irq_pin\":33}").has("also"));
    config.uart1_enable = true;
    assert(!get("uart/2").has("also"));
    assert(also(set("uart/3", "{\"enable\":true,\"rx_pin\":34,\"tx_pin\":-1,\"baud_rate\":9600}"), "rx_pin", "uart/2"));
    assert(also(get("uart/2"), "rx_pin", "uart/3"));
    config.uart0_enable = config.uart1_enable = config.uart2_enable = false;
    // T-Beam V1.2: 2, 12 and 15 are free as well, but the chip looks at them at its start.
    using fw::board::pinMask;
    assert(fw::settings::freePins(config) == pinMask(13, 14, 25, 36, 39));
    config.i2c_enable = true, config.i2c_sda_pin = 13, config.i2c_sck_pin = 14;
    config.pwr_gpio = 25;
    assert(fw::settings::freePins(config) == pinMask(36, 39));
    config.pwr_gpio = -1;
    assert(set("wiring", "{\"custom_wiring\":true}").status == 200 && set("radio_pins", "{\"cs_pin\":5}").status == 200 && config.rf.nss_gpio == 5);
    assert(set("wiring", "{\"custom_wiring\":false}").status == 200 && config.rf.nss_gpio == 18);
    reset();
    // A pin that does not exist, one of the flash memory, and none.
    assert(set("radio_pins", "{\"cs_pin\":24}").field("cs_pin").find("\"issue\":\"bad_pin\"") != std::string::npos);
    assert(set("i2c/2", "{\"sda_pin\":6}").status == 422 && set("i2c/2", "{\"sda_pin\":40}").status == 422 && !saves);
    assert(set("i2c/2", "{\"sda_pin\":-1,\"scl_pin\":39}").status == 200 && config.i2c1_sda_pin == -1 && config.i2c1_sck_pin == 39);
    // Both radios share the bus.
    assert(get("radio_pins").has("mosi_pin") && !get("radio2_pins").has("mosi_pin"));
    // A port that is on needs a speed. One that is off may have none.
    config.uart1_enable = false;
    config.uart1_baudrate = 0;
    assert(set("uart/2", "{\"tx_pin\":17}").status == 200 && config.uart1_tx_gpio == 17);
    assert(set("uart/2", "{\"enable\":true}").status == 422 && !config.uart1_enable);
    assert(set("uart/2", "{\"enable\":true,\"baud_rate\":921600}").status == 200 && config.uart1_baudrate == 921600);
    assert(get("uart/4").status == 404 && get("i2c/3").status == 404);
    // The server counts only when the receiver is there, and is an address.
    config.gnss_enable = false;
    config.gnss_channel = 2;
    config.gnss_tcp_host[0] = 0;
    config.gnss_tcp_port = 2947;
    gnssStarts = 0;
    assert(set("gnss", "{\"gnss_command\":\"$PMTK\"}").status == 200 && !gnssStarts);
    assert(set("gnss", "{\"gnss_port\":4}").field("server").find("\"issue\":\"missing\"") != std::string::npos);
    assert(set("gnss", "{\"gnss_port\":4,\"server\":\"host.example\"}").has("bad_address"));
    assert(set("gnss", "{\"gnss_port\":4,\"server\":\"10.0.0.2\",\"enable\":true}").status == 200 && gnssStarts == 1);
    assert(set("gnss", "{\"enable\":false}").status == 200 && gnssStarts == 1);
    std::strcpy(config.ppp_pin, "1234");
    config.ppp_enable = true;
    config.ppp_serial_baudrate = 115200;
    assert(get("modem").field("sim_pin").find("\"set\":true") != std::string::npos && !get("modem").has("1234"));
    assert(set("modem", "{\"sim_pin\":\"12\"}").status == 422 && set("modem", "{\"sim_pin\":\"12a4\"}").status == 422);
    assert(set("modem", "{\"modem_uart\":3}").status == 422 && set("modem", "{\"baud_rate\":0}").status == 422);
    assert(!std::strcmp(config.ppp_pin, "1234"));
    reset();
}

static void testSystem()
{
    reset();
    const auto set = [](const char *group, const char *values) { return patch(group, get(group).tag(), values); };
    // Nobody can lock the device open by clearing the login.
    assert(get("web_login").field("web_password") == "{\"key\":\"web_password\",\"set\":true,\"max\":63,\"needed\":true}");
    for (const char *none : {"{\"web_password\":\"\"}", "{\"web_password\":null}", "{\"web_user\":\"\"}"})
        assert(set("web_login", none).has("\"issue\":\"missing\"") && !std::strcmp(config.http_password, "pw") && !saves);
    // The new login counts from the next request on.
    const std::string old = login;
    assert(set("web_login", "{\"web_password\":\"new\"}").status == 200 && !std::strcmp(config.http_password, "new"));
    assert(get("clock").status == 401);
    std::strcpy(config.http_password, "pw");
    clockChanges = 0;
    assert(set("clock", "{\"time_zone\":5.75}").status == 200 && config.timeZone == 5.75F && clockChanges == 1);
    assert(set("clock", "{\"time_zone\":15}").status == 422 && set("clock", "{\"ntp_server\":\"\"}").status == 422 && clockChanges == 1);
    std::memset(config.path, 0, sizeof(config.path));
    assert(set("own_path/4", "{\"own_path\":\"WIDE1-1,WIDE2-1\"}").status == 200 && !std::strcmp(config.path[3], "WIDE1-1,WIDE2-1") && !config.path[2][0]);
    assert(get("own_path/5").status == 404);
    // Sleep without an end of it would start the device again and again.
    config.pwr_en = false;
    config.pwr_sleep_interval = 0;
    assert(set("power", "{\"enable\":true}").status == 422 && set("power", "{\"power_mode\":3}").status == 422);
    assert(set("power", "{\"enable\":true,\"sleep_time\":600}").status == 200 && config.pwr_en);
    // Nothing clears these two bits, so the device would never sleep.
    config.pwr_sleep_activate = ACTIVATE_QUERY | ACTIVATE_STATUS | ACTIVATE_WX;
    assert(set("wait", "{\"wait_tracker\":true}").status == 200 && config.pwr_sleep_activate == (ACTIVATE_WX | ACTIVATE_TRACKER));
    config.log = 1 << 9 | LOG_STATUS | LOG_FLASH;
    assert(set("log", "{\"log_flash\":false,\"log_weather\":true}").status == 200 && config.log == (1 << 9 | LOG_STATUS | LOG_WX));
    assert(set("display", "{\"brightness\":128,\"head_up\":false}").status == 200 && config.disp_brightness == 128 && !config.h_up);
    reset();
}

static void testDevice()
{
    const std::string path = "POST /api/v1/device/";
    const auto act = [&](const char *name, const std::string &body = "") { return talk(request(path + name, login, body)); };
    reset();
    restarts = 0;
    for (const char *name : {"restart", "factory", "reload", "time"})
    {
        assert(talk(request(path + name, "")).status == 401);
        assert(talk(request(path + name, login + "Origin: http://evil.example\r\n")).status == 403);
        const int byGet = talk(request("GET /api/v1/device/" + std::string(name), login)).status;
        assert(byGet == 404 || byGet == 405);
    }
    assert(!restarts && !saves && config.tx_timeslot == 2000 && !clockSetTo);
    TLM_SEQ = 7;
    assert(act("restart").body == "{}" && restarts == 1 && answered && !TLM_SEQ && !saves);
    onTrial = true;
    keyStored = true;
    assert(act("factory").status == 409 && config.tx_timeslot == 2000);
    onTrial = false;
    startTrial();
    settingsBusy = true;
    assert(act("factory").status == 503 && !plainTrial && !ownerActs && config.tx_timeslot == 2000 && keyStored);
    settingsBusy = false;
    saveWorks = false;
    LITTLEFS.names = {"/broken.cfg", "/trip.csv"};
    assert(act("factory").status == 500 && restarts == 1 && LITTLEFS.names.size() == 2);
    saveWorks = true;
    // The user has to know that the former owner may still send commands.
    keyStored = keyStuck = true;
    assert(act("factory").has("could not be removed") && restarts == 1);
    keyStuck = false;
    // An older file of settings may hold the passwords. The other files stay.
    LITTLEFS.stuck = true;
    assert(act("factory").has("/broken.cfg") && restarts == 1);
    LITTLEFS.stuck = false;
    {
        // A format holds the file system: the old file cannot be looked for.
        const auto format = fw::storage::FlashClaim::take();
        assert(act("factory").status == 503 && restarts == 1);
    }
    saves = 0;
    assert(act("factory").status == 200 && config.tx_timeslot == 25 && saves == 1 && restarts == 2 && answered && !keyStored);
    assert(LITTLEFS.names == std::set<std::string>{"/trip.csv"});
    assert(act("reload").status == 200);
    reloadResult = fw::settings::ReloadResult::Busy;
    assert(act("reload").status == 503);
    reloadResult = fw::settings::ReloadResult::Failed;
    assert(act("reload").status == 500);
    for (const char *bad : {"", "{", "{}", "[]", "{\"utc\":5}", "{\"utc\":\"1800000000\"}", "{\"utc\":-1}", "{\"utc\":99999999999}"})
        assert(act("time", bad).status == 400 && !clockSetTo);
    assert(act("time", "{\"utc\":1800000000}").status == 200 && clockSetTo == 1800000000 && restarts == 2);
    reset();
}

// Nothing of the other settings gets into an answer.
static void testSecrets()
{
    const auto mark = [](auto &field) { snprintf(field, sizeof(field), "SECRET"); };
    for (auto &station : config.wifi_sta)
    {
        mark(station.wifi_ssid);
        mark(station.wifi_pass);
    }
    mark(config.wifi_ap_ssid);
    mark(config.wifi_ap_pass);
    mark(config.wg_private_key);
    mark(config.wg_preshared_key);
    mark(config.ppp_pin);
    mark(config.mqtt_pass);
    mark(config.msg_key);
    mark(config.igate_mycall);
    for (const char *group : {"device", "clock", "own_path/1", "power", "wait", "log", "display", "gnss", "wiring", "radio_pins", "uart/1", "i2c/1", "commands", "message", "tnc", "modbus", "modem",
                              "radio", "radio2", "transmit", "server", "weather", "weather_sources", "sensor/3", "igate_beacon", "igate_channel/5",
                              "rf_to_inet"})
    {
        const std::string tag = get(group).tag();
        for (const Answer &answer : {get(group), check(group, "{}"), patch(group, tag, "{}"), patch(group, "0", "{}")})
            assert(!answer.has("SECRET") && !answer.has("\"pw\"") && !answer.has("admin"));
    }
}

// Every group as the device describes it, for limits.py: first with all zero, then with all
// parts switched on. The rows of a list are alike, so the first one stands for them.
static void printLimits()
{
    const auto print = [](const char *state) {
        std::string last;
        for (const Member &member : membersOf(config))
        {
            const size_t row = member.path.find('/');
            const std::string group = member.path.substr(0, row);
            if (group == last)
                continue;
            last = group;
            std::cout << state << ' ' << group << '\n';
            get(member.path); // It prints the answer.
        }
    };
    config = {};
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    print("off");
    reset();
    config.uart0_enable = config.ppp_enable = config.gnss_enable = config.msg_encrypt = config.vpn = config.en_mqtt = true;
    config.gnss_channel = 4;
    print("on");
}

// What a page shows of a number goes back without moving it, so a save without edits
// keeps every byte. A page sends nothing then; this also covers a value typed again.
static void testShownNumbers()
{
    reset();
    static Configuration before;
    const std::string group = "telemetry_number/1";
    for (const char *typed : {"\"factor_a\":0.0001,\"factor_b\":0.00001,\"factor_c\":-10.123",
                              "\"factor_a\":-0.00001,\"factor_b\":161.975,\"factor_c\":-1000000",
                              "\"factor_a\":999999,\"factor_b\":0.000123,\"factor_c\":1000.12"})
    {
        assert(patch(group, get(group).tag(), "{" + std::string(typed) + "}").status == 200);
        std::memcpy(&before, &config, sizeof(config));
        const Answer page = get(group);
        std::string shown;
        for (const char *key : {"factor_a", "factor_b", "factor_c"})
        {
            const std::string field = page.field(key);
            const size_t at = field.find("\"value\":") + 8;
            shown += (shown.empty() ? "\"" : ",\"") + std::string(key) + "\":" + field.substr(at, field.find(',', at) - at);
        }
        for (const std::string &values : {std::string("{}"), "{" + shown + "}"})
        {
            assert(patch(group, get(group).tag(), values).status == 200);
            assert(!std::memcmp(&before, &config, sizeof(config)));
        }
    }
}

int main(int argc, char **argv)
{
    // The names alone, for the check of docs/web-ui-map.md.
    if (argc > 1 && !std::strcmp(argv[1], "settings"))
    {
        for (const Member &member : membersOf(config))
            std::cout << member.path.substr(0, member.path.find('/')) << '.' << member.key << '\n';
        return 0;
    }
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerSettingsApi(server);
    fw::web::registerDeviceApi(server);
    server.onNotFound([](AsyncWebServerRequest *request) { request->send(404); });
    server.begin();
    if (argc > 1)
        return printLimits(), 0;
    reset();
    testLogin();
    testRead();
    testCheck();
    testStore();
    testRefused();
    testRows();
    testStations();
    testShownNumbers();
    testMembers();
    testOneBody();
    testChangedMeanwhile();
    testOwner();
    testSecretField();
    testWifi();
    testVpn();
    testMessage();
    testMqtt();
    testHardware();
    testSystem();
    testDevice();
    testSecrets();
    std::cerr << "Settings API passed\n";
}
