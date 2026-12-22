// Runs whole requests for the settings through the real web server library, the
// guard, the API and the tables.
#include "api_settings.h"
#include "app/power_activity.h"
#include "config.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include "request_guard.h"
#include "secret_group.h"
#include "sensors/lifecycle.h"
#include <ESPAsyncWebServer.h>
#include <functional>
#include <iostream>

Configuration config;
bool settingsHeld = false;
static bool settingsBusy = false, saveWorks = true;
SecretLive secretLive{};
static unsigned saves = 0, sensorResets = 0;
static unsigned setups[2] = {};
static Configuration atSetup;
// The poll does the setup as soon as the lock is free, so all values must be there.
void fw::radio::requestSetup(uint8_t channel)
{
    assert(settingsHeld);
    ++setups[channel - 1];
    atSetup = config;
}
static int32_t typeAtReset = -1;
bool initInterval = false;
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
bool fw::settings::save()
{
    assert(!settingsHeld);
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
    saves = 0;
    setups[0] = setups[1] = 0;
}

// Each row of a list has its own path, tag and values.
static void testRows()
{
    for (auto &sensor : config.sensor)
        sensor = {};
    std::strcpy(config.sensor[9].parm, "Tenth");
    config.sensor[9].type = 6;
    sensorResets = 0;
    initInterval = false;
    const Answer last = get("sensor/10");
    assert(last.field("name") == "{\"key\":\"name\",\"value\":\"Tenth\",\"max\":14}");
    assert(last.field("factor_a").find("\"advanced\":true") != std::string::npos && !get("sensor/1").has("Tenth"));
    for (const char *path : {"sensor", "sensor/", "sensor/0", "sensor/11", "sensor/-1", "sensor/1x", "sensor/ 1", "sensor/1/",
                             "sensor/99999999999999999999", "sensor/check", "radio/1", "weather/1"})
        assert(get(path).status == 404);
    assert(talk(request("GET " + api + "sensor/1", "")).status == 401 && get("sensor/1/check").status == 405);
    assert(check("sensor/10", "{\"type\":29}").field("type").find("\"issue\":\"out_of_range\"") != std::string::npos);
    assert(patch("sensor/10", last.tag(), "{\"type\":29}").status == 422 && !sensorResets && !saves);
    assert(patch("sensor/10", last.tag(), "{\"type\":8,\"unit\":\"hPa\",\"enable\":true}").has("\"saved\":true"));
    assert(config.sensor[9].type == 8 && config.sensor[9].enable && !std::strcmp(config.sensor[9].unit, "hPa"));
    assert(sensorResets == 1 && typeAtReset == 6 && !initInterval && !config.sensor[8].type && !config.sensor[0].type);
    assert(patch("sensor/10", last.tag(), "{\"type\":1}").status == 412 && sensorResets == 1);

    std::strcpy(config.wx_mycall, "N0CALL");
    config.wx_interval = 600;
    config.wx_lon = 100.50177F;
    const Answer station = get("weather");
    // A float keeps every digit that it has, and no more.
    assert(station.field("longitude") == "{\"key\":\"longitude\",\"unit\":\"\xc2\xb0\",\"value\":100.50177,\"min\":-180,\"max\":180}");
    assert(patch("weather", station.tag(), "{\"callsign\":\"e0test\",\"via_rf2\":true}").status == 200);
    assert(!std::strcmp(config.wx_mycall, "E0TEST") && config.wx_2rf2 && initInterval && sensorResets == 1);
    assert(patch("weather", get("weather").tag(), "{\"callsign\":\"\"}").has("\"issue\":\"missing\""));
    initInterval = false;
    const Answer sources = get("weather_sources");
    assert(sources.field("co2").find("\"value\":0,\"options\":[[0],[1],") != std::string::npos);
    assert(patch("weather_sources", sources.tag(), "{\"co2\":1010,\"rain\":2}").status == 200 && initInterval);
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
    initInterval = false;
    const Answer beacon = get("igate_beacon");
    assert(beacon.field("symbol") == "{\"key\":\"symbol\",\"value\":\"L&\",\"max\":2}");
    assert(patch("igate_beacon", beacon.tag(), "{\"symbol\":\"/>\",\"status\":\"hello\",\"via_rf2\":true}").status == 200);
    assert(!std::strcmp(config.igate_symbol, "/>") && !std::strcmp(config.igate_status, "hello") && config.igate_loc2rf2 && initInterval);
    assert(patch("igate_beacon", beacon.tag(), "{}").status == 412);
    assert(check("igate_beacon", "{\"use_gnss\":true}").field("latitude").find("\"active\":false") != std::string::npos);

    initInterval = false;
    const Answer third = get("igate_channel/3");
    assert(third.field("sensor").find("\"options\":[[0],[1],") != std::string::npos);
    assert(patch("igate_channel/3", third.tag(), "{\"name\":\"Volt\",\"sensor\":7,\"factor_c\":-2.5}").status == 200);
    assert(!std::strcmp(config.igate_tlm_PARM[2], "Volt") && config.igate_tlm_sensor[2] == 7 && config.igate_tlm_EQNS[2][2] == -2.5F);
    assert(!config.igate_tlm_sensor[1] && !config.igate_tlm_sensor[3] && !config.igate_tlm_EQNS[3][0] && !initInterval);
    assert(!get("igate_channel/2").has("Volt") && get("igate_channel/3").has("Volt"));
    assert(get("igate_channel/6").status == 404 && get("igate_channel").status == 404 && get("igate/1").status == 404);

    config.rf2inetFilter = config.inet2rfFilter = 0;
    assert(patch("rf_to_inet", get("rf_to_inet").tag(), "{\"pass_all\":true}").status == 200 && config.rf2inetFilter == 0x8000);
    assert(patch("inet_to_rf", get("inet_to_rf").tag(), "{\"pass_message\":true}").status == 200 && config.inet2rfFilter == 4);

    std::strcpy(config.digi_mycall, "N0CALL");
    assert(patch("digi", get("digi").tag(), "{\"backup\":true,\"callsign\":\"e0rpt\",\"repeat_delay\":1500}").status == 200);
    assert(config.digi_auto && !config.digi_en && !std::strcmp(config.digi_mycall, "E0RPT") && config.digi_delay == 1500 && initInterval);
    assert(patch("digi_channel/5", get("digi_channel/5").tag(), "{\"unit\":\"mA\"}").status == 200);
    assert(!std::strcmp(config.digi_tlm_UNIT[4], "mA") && !config.igate_tlm_UNIT[4][0]);
    assert(patch("digi_filter", get("digi_filter").tag(), "{\"pass_position\":true}").status == 200 && config.digiFilter == 128);
    assert(config.inet2rfFilter == 4);

    std::strcpy(config.trk_mycall, "N0CALL");
    config.trk_smartbeacon = true;
    config.trk_gps = initInterval = false;
    assert(patch("tracker", get("tracker").tag(), "{\"object\":\"Car 1\",\"ask_rssi\":true}").status == 200 && initInterval);
    assert(!std::strcmp(config.trk_item, "Car 1") && config.trk_rssi && !config.trk_snr);
    assert(check("tracker_position", "{\"use_gnss\":true}").field("interval").find("\"active\":false") != std::string::npos);
    assert(patch("tracker_channel/1", get("tracker_channel/1").tag(), "{\"sensor\":3}").status == 200 && config.trk_tlm_sensor[0] == 3);

    std::strcpy(config.tlm0_mycall, "N0CALL");
    assert(patch("telemetry", get("telemetry").tag(), "{\"interval\":9}").status == 422);
    assert(patch("telemetry", get("telemetry").tag(), "{\"interval\":60,\"names_interval\":600}").status == 200 && config.tlm0_data_interval == 60);
    assert(patch("telemetry_bit/8", get("telemetry_bit/8").tag(), "{\"state\":5,\"active_high\":true}").status == 200);
    assert(config.tml0_data_channel[12] == 5 && config.tlm0_BITS_Active == 0x80);
    assert(get("telemetry_number/6").status == 404 && get("telemetry_bit/9").status == 404);
    assert(patch("inet_to_rf", get("inet_to_rf").tag(), "{\"pass_all\":true}").status == 400);
    reset();
}

// Reading needs a login as well, and no refused request changes anything.
static void testLogin()
{
    const std::string body = "{\"values\":{\"power\":5}}", tag = get("radio").tag(), match = "If-Match: \"" + tag + "\"\r\n";
    for (const char *group : {"radio", "radio2", "transmit", "server", "weather", "weather_sources", "sensor/1", "igate", "igate_beacon",
                              "igate_channel/1", "rf_to_inet", "inet_to_rf", "digi", "digi_beacon", "digi_channel/1",
                              "digi_filter", "tracker", "tracker_position", "tracker_channel/1", "telemetry",
                              "telemetry_number/1", "telemetry_bit/8", "none"})
        for (const std::string &headers : {std::string(), std::string("Authorization: Basic admin:no\r\n")})
        {
            assert(talk(request("GET " + api + group, headers)).status == 401);
            assert(talk(request("POST " + api + group + "/check", headers, body)).status == 401);
            assert(talk(request("PATCH " + api + group, headers + match, body)).status == 401);
        }
    const std::string other = "Origin: http://evil.example\r\n";
    assert(talk(request("PATCH " + api + "radio", login + match + other, body)).status == 403);
    assert(talk(request("POST " + api + "radio/check", login + other, body)).status == 403);
    assert(config.rf.power == 10 && !saves && !setups[0]);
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
                              "tracker_position", "telemetry", "telemetry_number/5", "telemetry_bit/1"})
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
    assert(config.rf.type == RF_SX1262 && config.rf.mode == RF_MODE_LoRa && !saves && !setups[0]);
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
        assert(setups[0] == 1 && !setups[1] && atSetup.rf.power == -5 && atSetup.rf.cad && config.rf1.power == 10);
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
    assert(config.rf1.power == 17 && config.rf1.nss_gpio == 42 && setups[1] == 1 && !setups[0] && atSetup.rf1.power == 17);

    // A lost save is told, and the radio works with the values all the same.
    saveWorks = false;
    assert(patch("radio", get("radio").tag(), "{\"power\":4}").has("\"saved\":false"));
    assert(config.rf.power == 4 && setups[0] == 1);
    saveWorks = true;

    reset();
    assert(patch("transmit", get("transmit").tag(), "{\"tx_timeslot\":500}").status == 200 && config.tx_timeslot == 500);
    assert(patch("transmit", get("transmit").tag(), "{\"tx_timeslot\":60001}").status == 422 && config.tx_timeslot == 500);
    // AIS does not touch the server by itself.
    assert(patch("radio", get("radio").tag(), "{\"mode\":3,\"bandwidth\":14.6,\"freq\":161.975}").status == 200);
    assert(!std::strcmp(config.igate_host, "a.example") && config.aprs_port == 14580 && setups[0] == 1);
    std::strcpy(config.igate_mycall, "N0CALL");
    assert(patch("server", get("server").tag(), "{\"server\":\"aprs.nakhonthai.net\",\"port\":24580}").status == 200);
    assert(!std::strcmp(config.igate_host, "aprs.nakhonthai.net") && config.aprs_port == 24580);
    assert(!std::strcmp(config.igate_mycall, "N0CALL") && setups[0] == 1);
    reset();
}

static void testRefused()
{
    Configuration &now = config;
    const RadioConfig before = now.rf;
    const auto unchanged = [&] { return !std::memcmp(&before, &now.rf, sizeof(before)) && !saves && !setups[0]; };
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
    hidden(patch("secret", get("secret").tag(), "{\"password\":\"hunter3\"}"), 200, set);
    assert(!std::strcmp(secretLive.password, "hunter3"));
    hidden(patch("secret", get("secret").tag(), "{\"password\":\"\"}"), 200, none);
    assert(!secretLive.password[0]);
    assert(talk(request("GET " + api + "secret", "")).status == 401);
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
    mark(config.ppp_pin);
    mark(config.mqtt_pass);
    mark(config.msg_key);
    mark(config.igate_mycall);
    for (const char *group : {"radio", "radio2", "transmit", "server", "weather", "weather_sources", "sensor/3", "igate_beacon", "igate_channel/5",
                              "rf_to_inet"})
    {
        const std::string tag = get(group).tag();
        for (const Answer &answer : {get(group), check(group, "{}"), patch(group, tag, "{}"), patch(group, "0", "{}")})
            assert(!answer.has("SECRET") && !answer.has("\"pw\"") && !answer.has("admin"));
    }
}

int main()
{
    std::strcpy(config.http_username, "admin");
    std::strcpy(config.http_password, "pw");
    fw::web::guardRequests(server);
    fw::web::registerSettingsApi(server);
    server.onNotFound([](AsyncWebServerRequest *request) { request->send(404); });
    server.begin();
    reset();
    testLogin();
    testRead();
    testCheck();
    testStore();
    testRefused();
    testRows();
    testStations();
    testOneBody();
    testChangedMeanwhile();
    testSecretField();
    testSecrets();
    std::cerr << "Settings API passed\n";
}
