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
static fw::aprs::HeardSignal signals[SIGNALLISTSIZE]{};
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
static rfRxInfoType heardAs(float rssi = -120.5f, float snr = -10, uint32_t airtimeMs = 0, uint8_t codingRate = 0)
{
    rfRxInfoType info{};
    info.rssi = rssi;
    info.snr = snr;
    info.freqErr = -12345;
    info.airtimeMs = airtimeMs;
    info.codingRate = codingRate;
    info.lora = true;
    return info;
}
static std::string receive(const std::string &line, const char *call = "N0CALL-1", int radio = 1, rfRxInfoType info = heardAs())
{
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
    for (auto &signal : signals)
        signal = {};
}

static void testList()
{
    assert(get("/api/v1/stations") == "{\"stations\":[]}");
    receive("N0CALL-1>APRS,WIDE1-1*:!1345.00N/10030.00E-test");
    std::string list = get("/api/v1/stations");
    assert(has(list, "{\"stations\":[{\"row\":0,\"time\":") && has(list, "\"packet_type\":128,\"call\":\"N0CALL-1\",\"killed\":false,\"symbol\":\"/-\",\"path\":\"WIDE1-1*\",\"radio\":1,"
                     "\"position\":true,\"ambiguity\":0,\"distance\":38.7,\"bearing\":44,\"count\":1,\"rssi\":-120.5,\"freq_error\":-12345,"
                     "\"snr\":-10.0,\"airtime\":null,\"coding_rate\":null}]}"));
    // Only LoRa measures the frequency error, and only a radio measures anything.
    config.rf.mode = RF_MODE_AIS;
    receive("N0CALL-2>APRS,TCPIP*,qAC,T2TEST:>hello", "N0CALL-2", 0);
    list = get("/api/v1/stations", "", 200, 1024);
    assert(has(list, "\"rssi\":-120.5,\"freq_error\":-12345,\"snr\":-10.0,\"airtime\":null,\"coding_rate\":null},{\"row\":1,") &&
           has(list, "\"path\":\"TCPIP*,qAC,T2TEST\",\"radio\":0,\"position\":false,"
                     "\"ambiguity\":0,\"distance\":null,\"bearing\":null,\"count\":1,\"rssi\":null,\"freq_error\":null,"
                     "\"snr\":null,\"airtime\":null,\"coding_rate\":null}]}"));
    config.rf.mode = RF_MODE_LoRa;
#ifdef RF2
    config.rf1.mode = RF_MODE_AIS;
    assert(has(detail(receive("N0CALL-3>APRS:>hello", "N0CALL-3", 2, {2, -120.5f, 0, 0})), "\"radio\":2,\"position\":false,\"ambiguity\":0,\"distance\":null,\"bearing\":null,\"count\":1,\"rssi\":-120.5,\"freq_error\":null"));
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
    assert(has(text, "{\"parsed\":true,") && has(text, "\"packet_type\":128,") && has(text, "\"path\":\"<i>'*\"") && has(text, "\"snr\":-10.0,\"airtime\":null,\"coding_rate\":null,") && has(text, "\"destination\":\"APRS\",\"types\":[\"position\"],\"lat\":13.75000,\"lon\":100.50000,"
                     "\"altitude\":376.1,\"speed\":66.7,\"course\":88,\"comment\":\"<b>\\\"x\\\"</b>\",\"signal\":{\"direct\":0,\"digipeated\":1,"));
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
    fw::settings::busy = false;
}

// The signal of the latest packet in the row, and what the radio has heard of the station.
static void testSignal()
{
    clear();
    const std::string line = "N0CALL-1>APRS:>hello";
    receive(line, "N0CALL-1", 1, heardAs(-110, -5, 1810, 5));
    receive(line, "N0CALL-1", 1, heardAs(-100.5f, 7.25f, 1650, 8));
    // Of the digipeater: counted, not in the minimum, average and maximum.
    const std::string row = receive("N0CALL-1>APRS,WIDE1-1*:>hello", "N0CALL-1", 1, heardAs(-30, 12, 2000, 5));
    const std::string list = get("/api/v1/stations");
    assert(has(list, "\"rssi\":-30.0,\"freq_error\":-12345,\"snr\":12.0,\"airtime\":2000,\"coding_rate\":5}"));
    std::string text = detail(row);
    assert(has(text, "\"snr\":12.0,\"airtime\":2000,\"coding_rate\":5,"));
    assert(has(text, "\"signal\":{\"direct\":2,\"digipeated\":1,\"airtime\":5460,"
                     "\"rssi_min\":-110.0,\"rssi_avg\":-105.2,\"rssi_max\":-100.5,\"snr_min\":-5.0,\"snr_avg\":1.1,\"snr_max\":7.2},\"length\":"));

    // A change of mode cannot hide an old measurement or create one.
    config.rf.mode = RF_MODE_GFSK;
    text = detail(row);
    assert(has(text, "\"freq_error\":-12345,\"snr\":12.0,"));
    assert(has(text, "\"snr_min\":-5.0,\"snr_avg\":1.1,\"snr_max\":7.2},"));
    assert(receive(line, "N0CALL-1", 1, {1, -90, 0, 0}) == row);
    config.rf.mode = RF_MODE_LoRa;
    text = detail(row);
    assert(has(text, "\"freq_error\":null,\"snr\":null,"));
    assert(has(text, "\"snr_min\":-5.0,\"snr_avg\":1.1,\"snr_max\":7.2},"));
    assert(has(get("/api/v1/stations"), "\"rssi\":-90.0,\"freq_error\":null,\"snr\":null,"));
    assert(receive(line, "N0CALL-1", 1, {1, -80, 0, 0, 0, 0, true}) == row);
    text = detail(row);
    assert(has(text, "\"freq_error\":0,\"snr\":0.0,"));
    assert(has(text, "\"snr_min\":-5.0,\"snr_avg\":0.8,\"snr_max\":7.2},"));

    // Without a direct frame there is no minimum, and without any airtime no total.
    const std::string digipeated = receive("N0CALL-2>APRS,WIDE1-1*:>hello", "N0CALL-2");
    assert(has(detail(digipeated), "\"signal\":{\"direct\":0,\"digipeated\":1,\"airtime\":null,"
                                   "\"rssi_min\":null,\"rssi_avg\":null,\"rssi_max\":null,\"snr_min\":null,\"snr_avg\":null,\"snr_max\":null},"));
#ifdef RF2
    // Each radio has its own.
    config.rf1.mode = RF_MODE_LoRa;
    const std::string other = receive(line, "N0CALL-1", 2, heardAs(-80, 3, 100, 6));
    assert(has(detail(other), "\"signal\":{\"direct\":1,\"digipeated\":0,\"airtime\":100,\"rssi_min\":-80.0,"));
    assert(has(detail(row), "\"signal\":{\"direct\":4,"));
#endif
    // A packet from the Internet has no signal, also when the radio knows the station.
    text = detail(receive(line, "N0CALL-1", 0));
    assert(has(text, "\"rssi\":null,") && has(text, "\"snr\":null,\"airtime\":null,\"coding_rate\":null,") && text.find("\"signal\"") == std::string::npos);
    // The table has given the place to another station.
    for (auto &signal : signals)
        signal = {};
    assert(detail(row).find("\"signal\"") == std::string::npos);
    clear();
}

// Every value at its longest and every byte of the packet escaped: the answers are whole.
static void testLongest()
{
    clear();
    std::string longest = "N0CALL-6>APRS,WIDE1-1:!1345.00N/10030.00E-";
    longest.resize(fw::aprs::tnc2Capacity, '\1');
    std::string row;
    for (unsigned i = 0; i < 16; ++i)
        row = receive(longest, "N0CALL-6", 1, heardAs(-4000, -100, 100000000, 8));
    for (auto &signal : signals)
        if (signal.rfch)
        {
            signal.direct = signal.digipeated = signal.airtimeMs = UINT32_MAX;
            signal.rssiSum10 = int64_t{INT16_MIN} * UINT32_MAX;
            signal.snrCount = UINT32_MAX;
            signal.snrSum4 = int64_t{INT8_MIN} * UINT32_MAX;
        }
    const std::string text = detail(row);
    assert(has(text, "\"raw\":\"N0CALL-6>") && has(text, "\"signal\":{\"direct\":4294967295,"));
    fprintf(stderr, "Longest detail %zu of %zu bytes\n", text.size(), fw::web::stationDetailCapacity);

    // A full path of digipeaters is still written out in the list.
    clear();
    const std::string path = "WIDE10-10*,WIDE10-10*,WIDE10-10*,WIDE10-10*,WIDE10-10*,WIDE10-10*,WIDE10-10*,WIDE10-10*";
    receive("N0CALL-15>APRSWX-15," + path + ":;LEADERSHI*111111z4903.50N/07201.75W>", "N0CALL-15", 1, heardAs(-164.5f, -32, 100000000, 8));
    const std::string list = get("/api/v1/stations", "", 200, 1024);
    assert(has(list, "\"path\":\"" + path + "\"") && has(list, "\"airtime\":100000000,\"coding_rate\":8}"));
    fprintf(stderr, "Long list row %zu of %zu bytes\n", list.size() - 16, fw::web::stationCapacity);
    clear();
}

int main()
{
    heardSignals = signals;
    fw::web::registerStationApi(server);
    testList();
    testDetail();
    testSignal();
    testLongest();
}
