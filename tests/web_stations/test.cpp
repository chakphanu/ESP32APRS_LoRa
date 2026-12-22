#include "Arduino.h"
#include "api_dashboard.h"
#include "aprs/packet_type.h"
#include "config.h"
#include "config_persistence.h"
#include "history_storage.h"
#include "parse_aprs.h"
#include "position/ui.h"
#include "stations.h"
#include <ESPAsyncWebServer.h>
#include <cassert>
#include <cstdio>
#include <string>

Configuration config;
bool fw::settings::busy = false;
static fw::aprs::HistoryWorkspace workspace;
static TelemetryType telemetry[TLMLISTSIZE]{};
TelemetryType *Telemetry = telemetry;
static pkgListType records[PKGLISTSIZE]{};
pkgListType *pkgList = records;
fw::TaskMutex fw::aprs::historyMutex;
unsigned long millis() { return 42; }
static time_t clockValue = 1700000000;
time_t now() { return ++clockValue; }
static bool placed = true;
bool fw::position::captureUiBasePosition(double &lat, double &lon)
{
    lat = 13.5;
    lon = 100.25;
    return placed;
}

static AsyncWebServer server;

static std::string get(const char *path, const std::string &row = "", int status = 200, size_t step = 7)
{
    AsyncWebServerRequest request{row, {}};
    server.routes.at(path)(&request);
    assert(request.response->status == status);
    if (status != 200)
        return request.response->text;
    std::string text;
    uint8_t part[1024];
    while (const size_t count = request.response->fill(part, step, text.size()))
        text.append(reinterpret_cast<char *>(part), count);
    // The end stays the end.
    assert(!request.response->fill(part, step, text.size()));
    printf("%s\n", text.c_str());
    return text;
}

static bool has(const std::string &text, const std::string &part)
{
    const bool found = text.find(part) != std::string::npos;
    if (!found)
        fprintf(stderr, "No %s in %s\n", part.c_str(), text.c_str());
    return found;
}

// radio 0 is the Internet. The history takes only a plain call, but keeps the packet as it came.
static std::string receive(const std::string &line, const char *call = "N0CALL-1", int radio = 1)
{
    rfRxInfoType info{};
    info.rssi = -120.5f;
    info.snr = -10;
    info.freqErr = -12345;
    info.rfch = radio;
    const uint32_t version = packetHistoryVersion();
    const int row = pkgListUpdate(workspace, call, line.c_str(), pkgType(strchr(line.c_str(), ':') + 1), !radio, &info);
    assert(row >= 0 && packetHistoryVersion() != version);
    return std::to_string(row);
}
static std::string detail(const std::string &row) { return get("/api/v1/station", row); }

static void clear()
{
    for (auto &record : records)
    {
        free(record.raw);
        record = {};
    }
    for (auto &row : telemetry)
        row = {};
}

static void testList()
{
    assert(get("/api/v1/stations") == "{\"stations\":[]}");
    receive("N0CALL-1>APRS,WIDE1-1*:!1345.00N/10030.00E-test");
    std::string list = get("/api/v1/stations");
    assert(has(list, "{\"stations\":[{\"row\":0,\"time\":") && has(list, "\"call\":\"N0CALL-1\",\"killed\":false,\"symbol\":\"/-\",\"path\":\"WIDE1-1*\",\"radio\":1,"
                     "\"position\":true,\"ambiguity\":0,\"distance\":38.7,\"bearing\":44,\"count\":1,\"rssi\":-120.5,\"freq_error\":-12345}]}"));
    // Only LoRa measures the frequency error, and only a radio measures anything.
    config.rf.mode = RF_MODE_AIS;
    receive("N0CALL-2>APRS,TCPIP*,qAC,T2TEST:>hello", "N0CALL-2", 0);
    list = get("/api/v1/stations", "", 200, 1024);
    assert(has(list, "\"rssi\":-120.5,\"freq_error\":null},{\"row\":1,") && has(list, "\"path\":\"TCPIP*,qAC,T2TEST\",\"radio\":0,\"position\":false,"
                     "\"ambiguity\":0,\"distance\":null,\"bearing\":null,\"count\":1,\"rssi\":null,\"freq_error\":null}]}"));
    config.rf.mode = RF_MODE_LoRa;
#ifdef RF2
    config.rf1.mode = RF_MODE_AIS;
    assert(has(detail(receive("N0CALL-3>APRS:>hello", "N0CALL-3", 2)), "\"radio\":2,\"position\":false,\"ambiguity\":0,\"distance\":null,\"bearing\":null,\"count\":1,\"rssi\":-120.5,\"freq_error\":null"));
#endif
    // Without a position of its own the device knows no distance.
    placed = false;
    assert(has(get("/api/v1/stations"), "\"position\":true,\"ambiguity\":0,\"distance\":null,\"bearing\":null"));
    placed = true;
    clear();

    // Objects by their name, also those that are gone, and a position with digits left out.
    receive("N0CALL-1>APRS:;LEADER   *092345z4903.  N/07201.  W>gone");
    receive("N0CALL-1>APRS:;OTHER    _092345z4903.50N/07201.75W>gone");
    list = get("/api/v1/stations");
    assert(has(list, "\"object\":\"LEADER\",\"killed\":false,") && has(list, "\"ambiguity\":2,") && has(list, "\"object\":\"OTHER\",\"killed\":true,"));
    // A packet that cannot be read is no row of the list.
    clear();
    receive("W1AW>LONGDESTINATION:>hi", "N0CALL-5");
    assert(get("/api/v1/stations") == "{\"stations\":[]}");
    // Strange bytes: every row is whole, and the longest path of them is left out.
    clear();
    for (int i = 0; i < PKGLISTSIZE; ++i)
    {
        char call[11];
        snprintf(call, sizeof(call), "\"\"\"\"\"\"%03d", i);
        receive(std::string(call) + ">APRS," + std::string(180, i % 2 ? '\1' : '"') + "*:;\"\"\"\"\"\"\"\"\"*111111z1345.00N/10030.00E-", call + 6);
    }
    list = get("/api/v1/stations", "", 200, 1024);
    size_t rows = 0;
    for (size_t at = 0; (at = list.find("{\"row\":", at)) != std::string::npos; ++at)
        ++rows;
    assert(rows == PKGLISTSIZE && has(list, "\"path\":\"?\"") && has(list, "\"path\":\"\\\"\\\""));
    clear();
}

static void testDetail()
{
    std::string text = detail(receive("N0CALL-1>APRS,<i>'*:!1345.00N/10030.00E>088/036/A=001234<b>\"x\"</b>"));
    assert(has(text, "{\"parsed\":true,") && has(text, "\"path\":\"<i>'*\"") && has(text, "\"destination\":\"APRS\",\"types\":[\"position\"],\"lat\":13.75000,\"lon\":100.50000,"
                     "\"altitude\":376.1,\"speed\":66.7,\"course\":88,\"comment\":\"<b>\\\"x\\\"</b>\",\"snr\":-10.0,\"length\":"));
    text = detail(receive("N0CALL-1>APRS:!1345.00N/10030.00E>.../036"));
    assert(has(text, "\"speed\":66.7,\"course\":null"));
    assert(has(detail(receive("N0CALL-1>APRS:!1345.00N/10030.00E-")), "\"altitude\":null,\"speed\":null,\"course\":null"));
    assert(has(detail(receive("N0CALL-2>APRS::<b>A</b> :hello <b>you</b>{1", "N0CALL-2")), "\"to\":\"<b>A</b>\",\"message\":\"hello <b>you</b>\""));

    // The number of a channel, its value by the equation, and a channel without a number.
    receive("N0CALL-3>APRS::N0CALL-3 :PARM.Volt,<i>", "N0CALL-3");
    receive("N0CALL-3>APRS::N0CALL-3 :UNIT.V,x", "N0CALL-3");
    receive("N0CALL-3>APRS::N0CALL-3 :EQNS.0,0.1,0", "N0CALL-3");
    text = detail(receive("N0CALL-3>APRS:T#001,199,,3,4,5,10000001", "N0CALL-3"));
    assert(has(text, "\"sequence\":1,\"telemetry_of\":\"N0CALL-3\",\"channels\":[{\"channel\":1,\"name\":\"Volt\",\"unit\":\"V\",\"raw\":199,\"value\":19.9},{\"channel\":3,"));
    assert(has(text, "\"bits\":\"10000001\""));
    text = detail(receive("N0CALL-1>APRS:;LEADER   *092345z4903.50N/07201.75W>|ss11|"));
    assert(has(text, "\"telemetry_object\":\"LEADER\",\"telemetry_of\":\"N0CALL-1\",\"channels\":[{\"channel\":1,"));

    // The parser never runs. Only the packet itself is known.
    text = detail(receive("W1AW>LONGDESTINATION:>hi", "N0CALL-5"));
    assert(has(text, "{\"parsed\":false,") && has(text, "\"types\":[]") && has(text, "\"raw\":\"W1AW>LONGDESTINATION:>hi\"}") && text.find("comment") == std::string::npos);
    // The longest packet of the worst bytes still fits.
    std::string longest = "N0CALL-6>APRS:!1345.00N/10030.00E-";
    longest.resize(fw::aprs::tnc2Capacity, '\1');
    assert(has(detail(receive(longest, "N0CALL-6")), "\"raw\":\"N0CALL-6>"));
    for (const char *row : {"", "-1", "30", "999999999", "x9"})
        assert(row[0] == 'x' || has(get("/api/v1/station", row, 404), "no longer there"));
    clear();
    get("/api/v1/station", "0", 404);
    fw::settings::busy = true;
    get("/api/v1/station", "0", 503);
    get("/api/v1/stations", "", 503);
}

int main()
{
    fw::web::registerStationApi(server);
    testList();
    testDetail();
}
