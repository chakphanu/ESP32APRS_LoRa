#include "weather.h"
#include "weather/live.h"
#include "weather/report.h"
#include "config.h"
#include "config_persistence.h"
#include "aprs/tx.h"
#include "position/gnss.h"
#include "reports.h"
#include "core.h"
#include <freertos/FreeRTOS.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

using fw::data::ReadStatus;

Configuration config{};
SensorData sen[SENSOR_NUMBER]{};

namespace {

// Settings guard model: Read is a try-lock, Edit() waits.
bool locked;
bool mutexAvailable = true;
bool settingsBusy;
unsigned tryLocks, waitEdits, versionReads;

// Sensor snapshot model.
fw::sensor::SensorSnapshot published{};
ReadStatus nextStatus = ReadStatus::Ok;
uint32_t requestedVersion = 7;
unsigned copies;

// Position model.
fw::position::PositionSnapshot gnssFix{};
ReadStatus positionStatus = ReadStatus::Ok;
unsigned positionReads;

unsigned timeCalls, psramAttempts, internalAttempts;
bool refuseStorage;

} // namespace

namespace fw::settings {
bool editsAvailable() { return mutexAvailable; }
Edit::Edit() : Edit(true) {}
Edit::Edit(bool wait)
{
    assert(!locked);
    if (wait)
        ++waitEdits;
    else
        ++tryLocks;
    locked_ = mutexAvailable && (wait || !settingsBusy);
    if (locked_)
        locked = true;
}
Edit::~Edit() { unlock(); }
void Edit::unlock()
{
    if (locked_)
    {
        assert(locked);
        locked = locked_ = false;
    }
}
} // namespace fw::settings

uint32_t fw::sensor::requestedInputsVersion()
{
    // Captured together with the plan, under its guard.
    assert(locked || !mutexAvailable);
    ++versionReads;
    return requestedVersion;
}

ReadStatus fw::sensor::copyLatest(SensorSnapshot &out, uint32_t expected)
{
    assert(!locked);
    ++copies;
    if (nextStatus != ReadStatus::Ok)
        return nextStatus;
    if (expected != published.value.inputsVersion)
        return ReadStatus::ConfigChanged;
    out = published;
    return ReadStatus::Ok;
}

ReadStatus fw::sensor::copyCurrent(SensorSnapshot &out, uint32_t expected)
{
    const auto status = copyLatest(out, expected);
    if (status == ReadStatus::Ok)
        out.value.visible = out.value.current(millis());
    return status;
}

ReadStatus fw::gnss::capturePosition(fw::position::PositionSnapshot &out)
{
    assert(!locked);
    ++positionReads;
    if (positionStatus == ReadStatus::Ok)
        out = gnssFix;
    return positionStatus;
}

extern "C" time_t __wrap_time(time_t *out)
{
    assert(!locked);
    ++timeCalls;
    const time_t now = 1700000000;
    if (out)
        *out = now;
    return now;
}

extern "C" void *__real_calloc(size_t, size_t);
extern "C" void *__wrap_calloc(size_t count, size_t size)
{
    if (count == fw::wx::rainCapacity && size == sizeof(fw::wx::RainEntry))
    {
        assert(!locked);
        ++internalAttempts;
        if (refuseStorage)
            return nullptr;
    }
    return __real_calloc(count, size);
}

void *ps_calloc(size_t count, size_t size)
{
    assert(!locked && count == fw::wx::rainCapacity && size == sizeof(fw::wx::RainEntry));
    ++psramAttempts;
    return nullptr; // Exercise the internal-RAM fallback.
}

namespace {

constexpr char expectedRaw[] = "180/010g012t068r000p...P...h60b10130T3400H600";
constexpr char expectedJson[] =
    "{\"timeStamp\":\"1700000000\",\"windCourse\":\"180\",\"windSpeed\":\"16.1\","
    "\"windGust\":\"20.0\",\"Temperature\":\"20.00\",\"Humidity\":\"60.0\",\"Barometric\":\"1013.00\"}";
constexpr char fixedHeader[] = "N0CALL>APE32L:!1300.00N/10000.00E_";

void setRow(unsigned row, double sample)
{
    auto &value = published.value;
    value.rows[row] = {};
    value.rows[row].sample = sample;
    value.rows[row].average = sample + 1000;
    value.rows[row].sourceEpoch = 1;
    value.rows[row].sampledMs = millis();
    value.rows[row].sampleSeconds = 10;
    value.visible |= uint16_t(1u << row);
}

void configure()
{
    config = {};
    config.wx_flage = UINT32_MAX;
    config.wx_interval = 300;
    config.wx_lat = 13.0F;
    config.wx_lon = 100.0F;
    std::strcpy(config.wx_mycall, "N0CALL");
    std::strcpy(config.wx_comment, "WX");
    published = {};
    published.revision = 5;
    published.value.inputsVersion = requestedVersion;
    unsigned row = 0;
    for (const auto &field : {std::pair<unsigned, double>{0, 180}, {1, 16.1}, {2, 20}, {3, 20},
                              {4, 0}, {7, 60}, {8, 1013.0}})
    {
        config.wx_sensor_enable[field.first] = true;
        config.wx_sensor_ch[field.first] = uint8_t(row + 1);
        setRow(row++, field.second);
    }
}

std::string replaced(std::string text, const char *from, const char *to)
{
    const size_t at = text.find(from);
    assert(at != std::string::npos);
    return text.replace(at, std::strlen(from), to);
}

// Before any cycle the facades project without a summary: gust and rain are
// omitted, nothing advances and no rain storage is allocated.
void testFacadesBeforeCycle()
{
    configure();
    config.wx_flage = 0;
    const std::string noHistory = replaced(replaced(expectedRaw, "g012", "g..."), "r000", "r...");
    char buffer[500];
    tryLocks = waitEdits = copies = 0;
    assert(getRawWx(buffer, sizeof(buffer)) == int(noHistory.size()) && buffer == noHistory);
    // One try-lock for the plan, and no edit.
    assert(tryLocks == 1 && waitEdits == 0 && copies == 1 && config.wx_flage == 0);
    assert(getWxJson(buffer, sizeof(buffer), false) && buffer == std::string(expectedJson));
    assert(fw::wx::lastCycle() == 0 && internalAttempts == 0 && psramAttempts == 0);

    // Busy settings, a busy snapshot and bad buffers all leave an empty output.
    settingsBusy = true;
    const unsigned before = copies;
    assert(!getRawWx(buffer, sizeof(buffer)) && buffer[0] == 0 && copies == before);
    settingsBusy = false;
    nextStatus = ReadStatus::Busy;
    std::strcpy(buffer, "stale");
    assert(!getWxJson(buffer, sizeof(buffer), true) && buffer[0] == 0);
    nextStatus = ReadStatus::Ok;
    assert(!getRawWx(nullptr, 0) && !getWxJson(nullptr, 0, false));
    char small[] = "guard";
    assert(!getRawWx(small, 1) && small[0] == 0 && small[1] == 'u');
    assert(!getWxJson(small, 1, true) && small[0] == 0 && small[1] == 'u');
    assert(!locked);
}

bool known(const fw::wx::Live &live, unsigned field) { return live.valid & (1u << field); }

// What the Web shows between reports. It never moves the history or the settings.
void testLive(bool reported)
{
    configure();
    config.wx_flage = 0;
    config.wx_sensor_avg[3] = true;  // an average that is not there yet
    config.wx_sensor_avg[7] = true;
    config.wx_sensor_enable[5] = config.wx_sensor_enable[16] = config.wx_sensor_enable[25] = true;
    config.wx_sensor_ch[5] = 5;      // rain in 24 hours: a report never carries it
    config.wx_sensor_ch[16] = 8;
    config.wx_sensor_ch[25] = 9;     // no reading
    config.wx_sensor_ch[20] = 1;     // disabled
    setRow(7, 12.9);
    published.value.averaged = 1u << 5;
    ++published.revision;            // newer than the last report
    const uint32_t cycle = fw::wx::lastCycle();
    fw::wx::Live live;
    waitEdits = 0;
    assert(fw::wx::captureLive(live) && !waitEdits && !locked && !openSections);
    assert(live.bound == (0x7u | 1u << 3 | 1u << 4 | 1u << 5 | 1u << 7 | 1u << 8 | 1u << 16 | 1u << 25));
    assert(known(live, 0) && live.values[0] == 180 && live.values[3] == 20 && live.values[8] == 1013);
    assert(live.values[7] == 100);   // the average, 1060, limited as in a report
    assert(live.values[16] == 12.9F); // only a report rounds it
    assert(known(live, 4) && live.values[4] == 0);
    assert(!known(live, 5) && !known(live, 25) && !known(live, 20));
    assert(known(live, 2) == reported && (!reported || live.values[2] == 20));

    // A row of the type Other is no weather, whatever the settings say.
    config.sensor[config.wx_sensor_ch[3] - 1].type = SENSOR_OTHER;
    assert(fw::wx::captureLive(live) && !(live.bound & 1u << 3) && live.bound & 1u << 8);
    config.sensor[config.wx_sensor_ch[3] - 1].type = 0;
    assert(fw::wx::captureLive(live) && live.bound & 1u << 3);

    // Late by more than the retry of the sensor: shown and marked.
    const auto rowOf = [&](unsigned field) { return config.wx_sensor_ch[field] - 1u; };
    for (auto &row : published.value.rows)
        row.sampledMs = millis() - 40000;
    published.value.rows[rowOf(3)].sampledMs = millis() - 40001;
    assert(fw::wx::captureLive(live) && live.old == 1u << 3 && known(live, 3));
    published.value.rows[rowOf(3)].sampleSeconds = 11;
    assert(fw::wx::captureLive(live) && !live.old);
    published.value.rows[rowOf(3)].sampleSeconds = 10;

    published.value.rows[3].sample = NAN;
    assert(fw::wx::captureLive(live) && !known(live, 3) && known(live, 0) && !live.old);
    for (const auto status : {ReadStatus::Empty, ReadStatus::Busy, ReadStatus::ConfigChanged})
    {
        nextStatus = status;
        assert(fw::wx::captureLive(live) && live.bound && !live.valid);
    }
    nextStatus = ReadStatus::Ok;
    settingsBusy = true;
    assert(!fw::wx::captureLive(live) && !live.bound);
    settingsBusy = false;
    assert(fw::wx::lastCycle() == cycle && config.wx_flage == 0);
}

void testNotReady()
{
    configure();
    const uint32_t cycle = fw::wx::lastCycle();
    const unsigned rainCalls = internalAttempts;

    // Settings being edited: no snapshot is copied, nothing advances.
    settingsBusy = true;
    copies = 0;
    auto attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.frame && !attempt.planned && !attempt.sensorsReady() && copies == 0);
    settingsBusy = false;

    // Empty, Busy and ConfigChanged keep the frame's previous snapshot and
    // never reach the position, the clock or the history.
    attempt.frame->sensors.revision = 99;
    for (const auto status : {ReadStatus::Empty, ReadStatus::Busy, ReadStatus::ConfigChanged})
    {
        nextStatus = status;
        timeCalls = positionReads = 0;
        attempt = fw::aprs::prepareWeatherReport();
        assert(attempt.planned && attempt.sensors == status && !attempt.sensorsReady());
        assert(!attempt.positioned && !attempt.length && attempt.frame->sensors.revision == 99);
        assert(!timeCalls && !positionReads && fw::wx::lastCycle() == cycle);
    }
    nextStatus = ReadStatus::Ok;

    // A changed inputs version is detected by the copy; the next attempt
    // recaptures the plan with the new version and proceeds.
    published.value.inputsVersion = requestedVersion + 1;
    attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.sensors == ReadStatus::ConfigChanged && fw::wx::lastCycle() == cycle);
    ++requestedVersion;
    // A station without a rain sensor reports and takes no rain storage.
    config.wx_sensor_enable[4] = false;
    assert(fw::aprs::prepareWeatherReport().length && fw::wx::lastCycle() == cycle + 1);
    assert(internalAttempts == rainCalls && !psramAttempts);
    config.wx_sensor_enable[4] = true;
    versionReads = 0;
    // The first advance finds no rain storage; the cycle still reports and
    // the next one retries the allocation, then keeps it for the boot.
    refuseStorage = true;
    attempt = fw::aprs::prepareWeatherReport();
    assert(versionReads == 1 && attempt.sensorsReady() && fw::wx::lastCycle() == cycle + 2);
    assert(attempt.length && internalAttempts == rainCalls + 1);
    refuseStorage = false;
    assert(fw::aprs::prepareWeatherReport().length && internalAttempts == rainCalls + 2);
    assert(fw::aprs::prepareWeatherReport().length && internalAttempts == rainCalls + 2);
#ifdef BOARD_HAS_PSRAM
    assert(psramAttempts == 2);
#else
    assert(!psramAttempts);
#endif
}

void testCycle()
{
    configure();
    char buffer[500];
    const uint32_t cycle = fw::wx::lastCycle();
    tryLocks = waitEdits = copies = 0;
    auto attempt = fw::aprs::prepareWeatherReport();
    auto *frame = attempt.frame;
    assert(attempt.sensorsReady() && attempt.positioned && fw::wx::lastCycle() == cycle + 1);
    // One guard for the whole plan; flags already forced, so no edit.
    assert(tryLocks == 1 && waitEdits == 0 && copies == 1 && !locked);
    const std::string report = std::string(fixedHeader) + expectedRaw + "WX";
    assert(attempt.length == report.size() && frame->text == report);
    assert(frame->plan.interval == 300 && frame->station.latitude == 13.0);

    // Every renderer of the cycle reads the same frame; none advances.
    assert(fw::wx::renderAprs(*frame, buffer, sizeof(buffer)) == std::strlen(expectedRaw));
    assert(buffer == std::string(expectedRaw));
    // Long then short message in the same buffer: no stale tail.
    const size_t json = fw::wx::renderJson(*frame, false, frame->text, sizeof(frame->text));
    assert(json == std::strlen(expectedJson) && std::strlen(frame->text) == json);
    assert(frame->text == std::string(expectedJson));
    assert(!fw::wx::renderJson(*frame, true, frame->text, 8) && frame->text[0] == 0);
    assert(getRawWx(buffer, sizeof(buffer)) && buffer == std::string(expectedRaw));
    assert(fw::wx::lastCycle() == cycle + 1);

    // A later publication is not combined with this cycle's gust and rain.
    published.revision++;
    assert(getRawWx(buffer, sizeof(buffer)));
    assert(buffer == replaced(replaced(expectedRaw, "g012", "g..."), "r000", "r..."));

    // The frame is allocated once and the rain ring once.
    const unsigned rainCalls = internalAttempts;
    attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.frame == frame && internalAttempts == rainCalls);
}

// The gust peak covers five advanced cycles. Not-ready attempts and renders
// in between must not consume a slot.
void testGustWindow()
{
    configure();
    char buffer[500];
    published.value.rows[2].sample = 45; // 28 mph
    assert(fw::aprs::prepareWeatherReport().length);
    published.value.rows[2].sample = 10; // 6 mph
    for (int i = 0; i < 4; ++i)
    {
        nextStatus = ReadStatus::Busy;
        assert(!fw::aprs::prepareWeatherReport().sensorsReady());
        nextStatus = ReadStatus::Ok;
        const auto attempt = fw::aprs::prepareWeatherReport();
        assert(std::strstr(attempt.frame->text, "g028"));
        assert(fw::wx::renderAprs(*attempt.frame, buffer, sizeof(buffer)) && std::strstr(buffer, "g028"));
        assert(getRawWx(buffer, sizeof(buffer)) && std::strstr(buffer, "g028"));
    }
    assert(std::strstr(fw::aprs::prepareWeatherReport().frame->text, "g006"));
}

// An overdue reading is left out like one that never came. The others go on.
void testOverdue()
{
    configure();
    char buffer[500];
    constexpr unsigned gustRow = 2, temperatureRow = 3, rainRow = 4;
    auto &rows = published.value.rows;
    const auto age = [&](unsigned row, uint32_t ms) { rows[row].sampledMs = millis() - ms; };
    const auto report = [&] { return fw::aprs::prepareWeatherReport().frame; };

    age(temperatureRow, 40000);
    assert(std::strstr(report()->text, "t068"));
    age(temperatureRow, 40001);
    auto *frame = report();
    assert(std::strstr(frame->text, "t...r000p...P...h60b") && std::strstr(frame->text, "H600"));
    assert(!std::strchr(frame->text, 'T'));
    assert(fw::wx::renderJson(*frame, false, buffer, sizeof(buffer)));
    assert(!std::strstr(buffer, "Temperature") && std::strstr(buffer, "\"Humidity\":\"60.0\""));
    published.value.averaged = 0x3ff; // The average of an overdue row is as old.
    frame = report();
    assert(fw::wx::renderJson(*frame, true, buffer, sizeof(buffer)));
    assert(!std::strstr(buffer, "Temperature") && std::strstr(buffer, "\"Humidity\":\"1060.0\""));
    published.value.averaged = 0;
    assert(getRawWx(buffer, sizeof(buffer)) && std::strstr(buffer, "t..."));
    assert(getWxJson(buffer, sizeof(buffer), false) && !std::strstr(buffer, "Temperature"));
    age(temperatureRow, 0);
    assert(std::strstr(report()->text, "t068"));

    // Rain that fell while the counter was overdue counts once, when it is back.
    rows[rainRow].sample = 1;
    frame = report();
    const float before = frame->view.rain24hr;
    assert(std::strstr(frame->text, "r004"));
    age(rainRow, 40001);
    rows[rainRow].sample = 2.5; // Not read by anything: the row is out.
    for (int i = 0; i < 2; ++i)
    {
        frame = report();
        assert(std::strstr(frame->text, "r...") && frame->view.rain24hr == before);
    }
    age(rainRow, 0);
    frame = report();
    assert(std::strstr(frame->text, "r010") && frame->view.rain24hr == before + 1.5F);
    assert(report()->view.rain24hr == before + 1.5F);

    // An overdue gust does not fill the window of five reports again.
    rows[gustRow].sample = 45;
    assert(std::strstr(report()->text, "g028"));
    age(gustRow, 40001);
    for (int i = 0; i < 5; ++i)
        assert(std::strstr(report()->text, "g..."));
    age(gustRow, 0);
    rows[gustRow].sample = 10;
    assert(std::strstr(report()->text, "g006"));

    // Nothing left: the same report as with no valid sensor at all.
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
        age(row, 40001);
    const std::string overdue = report()->text;
    published.value.visible = 0;
    assert(overdue == report()->text && overdue == std::string(fixedHeader) + ".../...g...t...r...p...P...h..b.....WX");
}

// The sensors and the weather page have A, and the reports have mA.
void testCurrent()
{
    configure();
    config.wx_sensor_enable[24] = true;
    config.wx_sensor_ch[24] = 9;
    char buffer[500];
    const struct { double amperes; const char *aprs, *json; } cases[] = {
        {0.150, "I0150", "\"Current\":\"150.000\""}, {-0.0126, "I-0013", "\"Current\":\"-12.600\""},
        {1.25, "I1250", "\"Current\":\"1250.000\""}, {12, "H600WX", "\"Current\":\"12000.000\""}};
    for (const auto &entry : cases)
    {
        setRow(8, entry.amperes);
        auto *frame = fw::aprs::prepareWeatherReport().frame;
        assert(std::strstr(frame->text, entry.aprs));
        assert(fw::wx::renderJson(*frame, false, buffer, sizeof(buffer)) && std::strstr(buffer, entry.json));
        fw::wx::Live live;
        assert(fw::wx::captureLive(live) && live.values[24] == float(entry.amperes));
    }
}

void testGnss()
{
    configure();
    config.wx_gps = true;
    gnssFix = {};
    gnssFix.revision = 3;
    gnssFix.value = fw::position::fixed(-13.25, -100.5, 40.0);
    gnssFix.value.source = fw::position::Source::Gnss;
    gnssFix.value.qualityValid = true;
    mslAltitude = 0;

    // Busy, Empty and no fix: no report and no advance; never an older fix.
    for (const auto status : {ReadStatus::Busy, ReadStatus::Empty})
    {
        positionStatus = status;
        const uint32_t cycle = fw::wx::lastCycle();
        const auto attempt = fw::aprs::prepareWeatherReport();
        assert(attempt.sensorsReady() && !attempt.positioned && !attempt.length);
        assert(fw::wx::lastCycle() == cycle);
    }
    positionStatus = ReadStatus::Ok;
    gnssFix.value.valid = false;
    uint32_t cycle = fw::wx::lastCycle();
    assert(!fw::aprs::prepareWeatherReport().positioned && fw::wx::lastCycle() == cycle);
    gnssFix.value.valid = true;

    // SAT and HDOP of the same publication decide the altitude.
    gnssFix.value.quality = {5, 499};
    auto attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.positioned && fw::wx::lastCycle() == cycle + 1 && mslAltitude == 0.0F);
    assert(std::strstr(attempt.frame->text, ":!1315.00S/10030.00W_"));
    gnssFix.value.quality = {6, 500};
    fw::aprs::prepareWeatherReport();
    assert(mslAltitude == 0.0F);
    gnssFix.value.quality = {6, 499};
    fw::aprs::prepareWeatherReport();
    assert(mslAltitude == 40.0F);
    gnssFix.value.quality = {0, 9999};
    gnssFix.value.altitudeCm = 6000;
    fw::aprs::prepareWeatherReport();
    assert(mslAltitude == 40.0F);
    // Kept values that would pass are not a reading once a bit is withdrawn.
    gnssFix.value.quality = {6, 499};
    gnssFix.value.qualityValid = false;
    fw::aprs::prepareWeatherReport();
    assert(mslAltitude == 40.0F);
    gnssFix.value.qualityValid = true;
    gnssFix.value.altitudeValid = false;
    fw::aprs::prepareWeatherReport();
    assert(mslAltitude == 40.0F);
    gnssFix.value.altitudeValid = true;
    fw::aprs::prepareWeatherReport();
    assert(mslAltitude == 60.0F);

    // Fixed logs use the station position without consulting the receiver.
    positionReads = 0;
    config.wx_gps = false;
    config.wx_alt = 60;
    config.log = 1 << 3;
    positionStatus = ReadStatus::Busy;
    attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.positioned && positionReads == 0 && mslAltitude == 60.0F);
    assert(attempt.frame->station.latitude == 13.0 && attempt.frame->station.speedCentiKnots == 0);
    positionStatus = ReadStatus::Ok;
    attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.positioned && positionReads == 0 && attempt.frame->station.latitude == 13.0);
    config.log = 0;
    positionReads = 0;
    fw::aprs::prepareWeatherReport();
    assert(positionReads == 0);
}

void testNumericComment()
{
    configure();
    for (bool &enabled : config.wx_sensor_enable)
        enabled = false;
    std::strcpy(config.wx_comment, "2nd sensor");
    constexpr unsigned tds = 14;
    config.wx_sensor_enable[tds] = true;
    config.wx_sensor_ch[tds] = 1;
    setRow(0, 340);

    auto attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.length);
    assert(attempt.frame->text == std::string(fixedHeader) +
                                  ".../...g...t...r...p...P...h..b.....W340 2nd sensor");

    config.wx_sensor_enable[tds] = false;
    config.wx_sensor_enable[3] = true;
    config.wx_sensor_ch[3] = 1;
    setRow(0, -20);
    attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.length);
    assert(attempt.frame->text == std::string(fixedHeader) +
                                  ".../...g...t-04r...p...P...h..b.....T-200 2nd sensor");
}

void testPlan()
{
    configure();
    // Object reports have a time stamp, whatever the setting says.
    std::strcpy(config.wx_object, "WX-OBJ");
    config.wx_path = 13;
    std::strcpy(config.path[0], "WIDE2-2");
    config.sensor[0].averagerate = 60;
    config.sensor[0].samplerate = 60;
    config.sensor[1].averagerate = 120;
    config.sensor[1].samplerate = 60;
    std::memcpy(config.sensor[1].unit, "0123456789", 10); // No terminator.
    tryLocks = waitEdits = 0;
    auto attempt = fw::aprs::prepareWeatherReport();
    const auto &plan = attempt.frame->plan;
    assert(tryLocks == 1 && waitEdits == 0 && !config.wx_timestamp && plan.timestamp);
    assert(plan.objectReport && plan.objectLength == 6 && std::strcmp(plan.object, "WX-OBJ   ") == 0);
    assert(std::strcmp(plan.columns.units[1], "0123456789") == 0);
    assert((plan.columns.shortAverage & 3) == 1);
    const std::string object = "N0CALL>APE32L,WIDE2-2:;WX-OBJ   *142213z1300.00N/10000.00E_";
    assert(attempt.frame->text == object + expectedRaw + "WX");
    config.wx_object[0] = 0;
    config.wx_path = 1;
    config.wx_ssid = 9;
    attempt = fw::aprs::prepareWeatherReport();
    assert(tryLocks == 2 && waitEdits == 0);
    assert(attempt.frame->text == std::string("N0CALL-9>APE32L-1:!1300.00N/10000.00E_") +
                                      expectedRaw + "WX");
    assert(std::strlen(attempt.frame->text) == attempt.length);

    // Full-width settings without a terminator are kept whole: a 72-byte
    // user path and a 10-byte callsign.
    config.wx_path = 14;
    config.wx_ssid = 0;
    config.wx_timestamp = true;
    std::memset(config.path[1], 'P', sizeof(config.path[1]));
    std::memset(config.path[2], 'X', sizeof(config.path[2]));
    std::memcpy(config.wx_mycall, "AB1CDEFGHI", sizeof(config.wx_mycall));
    attempt = fw::aprs::prepareWeatherReport();
    const std::string fullPath(sizeof(config.path[1]), 'P');
    assert(fullPath.size() == 72);
    assert(attempt.frame->text == std::string("AB1CDEFGHI>APE32L,") + fullPath +
                                      ":@142213z1300.00N/10000.00E_" + expectedRaw + "WX");
    assert(std::strlen(attempt.frame->text) == attempt.length);
    std::strcpy(config.wx_mycall, "N0CALL");

#ifdef MQTT
    config.en_mqtt = true;
    config.mqtt_topic_flag = 1 << 1;
    assert(fw::aprs::prepareWeatherReport().frame->plan.mqtt);
    config.mqtt_topic_flag = 1;
    assert(!fw::aprs::prepareWeatherReport().frame->plan.mqtt);
#endif

    // Without a settings mutex the boot settings are read and never written.
    mutexAvailable = false;
    config.wx_flage = 0;
    config.wx_timestamp = false;
    std::strcpy(config.wx_object, "OBJ");
    attempt = fw::aprs::prepareWeatherReport();
    assert(attempt.length && config.wx_flage == 0 && !config.wx_timestamp);
    assert(std::strstr(attempt.frame->text, ";OBJ      *142213z"));
    mutexAvailable = true;
}

} // namespace

int main()
{
    testFacadesBeforeCycle();
    testLive(false);
    testNotReady();
    testCycle();
    testGustWindow();
    testOverdue();
    testCurrent();
    testGnss();
    testPlan();
    testLive(true);
    testNumericComment();
    assert(!locked);
}
