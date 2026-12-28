#include <Arduino.h>
#include "board/rtc.h"
#include "main.h"
#include "config_persistence.h"
#include "storage/log.h"
#include "storage/log_store.h"
#include <esp_heap_caps.h>
#include "position/gnss.h"
#include "aprs/position.h"
#include "LITTLEFS.h"
#include "nvs.h"
#include <map>
#include "TimeLib.h"
#include "storage/flash_gate.h"
#include <new>
#include <vector>
#include <unistd.h>

using fw::data::ReadStatus;
using fw::sensor::SensorSnapshot;
using fw::position::PositionData;
using fw::position::PositionSnapshot;

Configuration config{};
MockFS LITTLEFS;
// Every call of the file system holds it, so that no format frees the descriptor under it.
static bool volumeHeld() { return !fw::storage::FlashClaim::take(); }
double LastLat = 0;
double LastLng = 0;
time_t lastTimeStamp = 0;

static bool failNew = false;

void *operator new(size_t size, const std::nothrow_t &) noexcept
{
    return failNew ? nullptr : std::malloc(size);
}

namespace {

bool settingsLocked = false;
bool mutexAvailable = true;
bool settingsBusy = false;
unsigned requested = 0;
unsigned sensorCopies = 0;
unsigned gnssCopies = 0;
uint32_t expectedVersion = 2;
ReadStatus sensorStatus = ReadStatus::Ok;
ReadStatus gnssStatus = ReadStatus::Ok;
SensorSnapshot published{};
PositionSnapshot positionSource{};
std::vector<std::string> lines;
std::string filename;
bool existing = false;
std::string content; // Of the file, for a reader.
size_t writeLimit = SIZE_MAX; // A full file system takes no more.
std::map<std::string, uint32_t> nvs;
bool nvsBroken = false;
unsigned nvsWrites = 0, nvsOpens = 0;
bool failOpen = false;
bool failTruncate = false, failRead = false;
size_t loseOnClose = 0;
bool headerMutation = false;
bool closed = false;
unsigned fileCalls = 0;
unsigned long fakeMillis = 0;
time_t fakeNow = 1700000000;
time_t synced = 0;
unsigned rtcWrites = 0;
unsigned makeTimeCalls = 0;
tmElements_t decoded{};

void reset()
{
    config = {};
    config.log = LOG_FLASH;
    fileCalls = 0;
    settingsLocked = false;
    mutexAvailable = true;
    settingsBusy = false;
    requested = sensorCopies = gnssCopies = 0;
    expectedVersion = 2;
    sensorStatus = gnssStatus = ReadStatus::Ok;
    published = {};
    published.revision = 4;
    published.value.inputsVersion = 2;
    published.value.visible = 0xffff & ~(1 << 3);
    // The producer sets an averaged bit exactly when it stores an average.
    published.value.averaged = 0xffff & ~(1 << 2);
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        auto &row = published.value.rows[i];
        row.sample = 10.25 + i;
        row.average = 100.25 + i;
        row.averagedMs = i == 2 ? 0 : 200;
        row.sampledMs = uint32_t(millis());
    }
    positionSource = {};
    positionSource.revision = 1;
    positionSource.value.latitude = 13.1;
    positionSource.value.longitude = 100.2;
    positionSource.value.speedCentiKnots = 540;
    positionSource.value.courseDeg = 90;
    positionSource.value.valid = true;
    positionSource.value.motionValid = true;
    positionSource.value.source = fw::position::Source::Gnss;
    existing = failOpen = headerMutation = closed = false;
    failTruncate = failRead = false;
    loseOnClose = 0;
    lines.clear();
    filename.clear();
    content.clear();
    writeLimit = SIZE_MAX;
    nvs.clear();
    nvsBroken = false;
    nvsWrites = nvsOpens = 0;
    fakeNow = 1700000000;
    synced = 0;
    rtcWrites = makeTimeCalls = 0;
    decoded = {};
    LastLat = LastLng = 0;
    lastTimeStamp = 0;
}

void role(uint8_t (&channels)[5], bool (&averages)[5],
          char (&parameters)[5][10], char (&units)[5][8])
{
    for (unsigned i = 0; i < 4; ++i)
    {
        // The cell has the reading of the sensor, not the value of the telemetry channel.
        std::snprintf(config.sensor[i].unit, sizeof(config.sensor[i].unit), "U%u", i + 1);
        channels[i] = i + 1;
        averages[i] = i != 0;
        std::snprintf(parameters[i], sizeof(parameters[i]), "C%u", i + 1);
        std::snprintf(units[i], sizeof(units[i]), "T%u", i + 1);
    }
}

void mutateMetadata()
{
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        published.value.rows[i].sample += 1000;
        published.value.rows[i].average += 1000;
    }
    config.trk_tlm_sensor[0] = config.igate_tlm_sensor[0] = config.digi_tlm_sensor[0] = 0;
    std::strcpy(config.sensor[0].unit, "Bad");
    positionSource.value.latitude = 14.2;
    positionSource.value.longitude = 101.3;
    positionSource.value.speedCentiKnots = 1080;
    positionSource.value.courseDeg = 95;
}

constexpr const char *header = "dd/mm/yyyy h:m:s,Latitude,Longitude,Speed(kph),Course(\302\260)";
constexpr const char *rowPrefix = "2023-11-14 22:13:20,13.25000,100.50000,";
using PositionLogger = void (*)(const PositionData &);

struct Role {
    const char *filename;
    PositionLogger logPosition;
    uint8_t (&channels)[5];
    bool (&averages)[5];
    char (&parameters)[5][10];
    char (&units)[5][8];
};

Role roles[] = {
    {"/trk_112023.csv", logTracker, config.trk_tlm_sensor, config.trk_tlm_avg,
     config.trk_tlm_PARM, config.trk_tlm_UNIT},
    {"/igate_112023.csv", logIGate, config.igate_tlm_sensor, config.igate_tlm_avg,
     config.igate_tlm_PARM, config.igate_tlm_UNIT},
    {"/digi_112023.csv", logDigi, config.digi_tlm_sensor, config.digi_tlm_avg,
     config.digi_tlm_PARM, config.digi_tlm_UNIT}
};

void call(const Role &entry)
{
    entry.logPosition(fw::position::fixed(13.25, 100.5, 42.5));
    assert(!settingsLocked);
}

void checkRow(const char *values)
{
    assert(!lines.empty());
    assert(lines.back() == std::string(rowPrefix) + values);
}

void checkTelemetry(const Role &entry)
{
    // Settings busy before this log ever captured a column plan: no row.
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    settingsBusy = true;
    call(entry);
    assert(lines.empty() && filename.empty());
    assert(requested == 0 && sensorCopies == 0 && gnssCopies == 0);

    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    headerMutation = true;
    call(entry);
    assert(filename == entry.filename);
    assert(lines.size() == 2 && closed);
    assert(lines[0] == std::string(header) + ",C1(U1),C2(U2),C3(U3),C4(U4)");
    checkRow("0.00,0,10.25,101.25,12.25,");
    assert(LastLat == 0 && LastLng == 0 && lastTimeStamp == 0);
    assert(requested == 1 && sensorCopies == 1 && gnssCopies == 0);

    for (auto status : {ReadStatus::Empty, ReadStatus::Busy, ReadStatus::ConfigChanged})
    {
        reset();
        role(entry.channels, entry.averages, entry.parameters, entry.units);
        sensorStatus = status;
        call(entry);
        assert(lines.size() == 2 && closed);
        // Unavailable readings leave every cell empty.
        checkRow("0.00,0,,,,");
        assert(requested == 1 && sensorCopies == 1 && gnssCopies == 0);
    }

    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    expectedVersion = 3;
    call(entry);
    checkRow("0.00,0,,,,");

    // An overdue row leaves its cell empty, the others keep theirs.
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    published.value.rows[1].sampledMs -= fw::sensor::readRetryMs + 1;
    call(entry);
    checkRow("0.00,0,10.25,,12.25,");

    // Settings busy after a capture: the row uses the last captured plan
    // (version 3 from the previous call), not the live settings.
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    call(entry);
    checkRow("0.00,0,10.25,101.25,12.25,");
    reset();
    settingsBusy = true;
    call(entry);
    assert(lines.size() == 2 && lines[0] == std::string(header) + ",C1(U1),C2(U2),C3(U3),C4(U4)");
    checkRow("0.00,0,10.25,101.25,12.25,");
    assert(requested == 0 && sensorCopies == 1 && gnssCopies == 0);
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    expectedVersion = 3;
    call(entry);
    reset();
    settingsBusy = true;
    call(entry);
    checkRow("0.00,0,,,,");
    assert(requested == 0 && sensorCopies == 1);

    reset();
    mutexAvailable = false;
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    call(entry);
    checkRow("0.00,0,10.25,101.25,12.25,");

    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    existing = true;
    content = std::string(header) + ",C1(U1),C2(U2),C3(U3),C4(U4)\r\n" + rowPrefix + "\r\n";
    call(entry);
    assert(lines.size() == 1 && closed);
    checkRow("0.00,0,10.25,101.25,12.25,");

    reset();
    failOpen = true;
    call(entry);
    assert(lines.empty() && !closed && lastTimeStamp == 0);

    reset();
    call(entry);
    assert(lines[0] == header);
    checkRow("0.00,0");

    reset();
    gnssStatus = ReadStatus::Busy;
    LastLat = 1;
    LastLng = 2;
    lastTimeStamp = 3;
    call(entry);
    checkRow("0.00,0");
    assert(LastLat == 1 && LastLng == 2 && lastTimeStamp == 3);
}

// The number of header lines that one row writes into a file that is there.
unsigned headersOf(const Role &entry)
{
    lines.clear();
    existing = true;
    call(entry);
    assert(!lines.empty() && lines.size() <= 2 && lines.back().rfind(rowPrefix, 0) == 0);
    assert(lines.size() == 1 || lines[0].rfind(header, 0) == 0);
    return lines.size() - 1;
}

// Run in a fresh process, with the file left by an earlier boot. A cached
// top header is no evidence about the last one.
void checkRestart(const Role &entry)
{
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    const auto line = std::string(rowPrefix) + "0.00,0,1,2,3,4\r\n";
    const auto old = std::string(header) + ",C1(mA),C2(U2),C3(U3),C4(U4)\r\n";
    const auto latest = std::string(header) + ",C1(A),C2(U2),C3(U3),C4(U4)\r\n";
    content = old + line + latest + line;
    std::strcpy(config.sensor[0].unit, "mA");
    assert(headersOf(entry) == 1 && lines[0] + "\r\n" == old);
    assert(headersOf(entry) == 0);

    // A different file length requires another look. Last header straddles
    // a read buffer, and the first header disagrees with it.
    content = latest + line + line + old + line;
    assert(headersOf(entry) == 0);
    assert(!nvsOpens);
}

// Every row in a file stands below a header with its own units.
void checkHeaders(const Role &entry)
{
    const auto unit = [](const char *text) { std::strcpy(config.sensor[0].unit, text); };
    // Written by a version that has the header only at the top.
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    unit("mA");
    content = std::string(header) + ",C1(mA),C2(U2),C3(U3),C4(U4)\r\n" + rowPrefix + "\r\n";
    assert(headersOf(entry) == 0 && nvsWrites == 0);
    unit("A");
    assert(headersOf(entry) == 1 && lines[0] == std::string(header) + ",C1(A),C2(U2),C3(U3),C4(U4)");
    const auto calls = fileCalls;
    assert(headersOf(entry) == 0 && headersOf(entry) == 0);
    // Only exists, recoverLogEnd and append for each warm write.
    assert(fileCalls == calls + 6 && !nvsOpens);
    // Back to the header at the top of the file, which is not the last one.
    unit("mA");
    assert(headersOf(entry) == 1 && headersOf(entry) == 0 && !nvsWrites);
    // One text is the start of the other.
    entry.channels[3] = 0;
    assert(headersOf(entry) == 1 && headersOf(entry) == 0);

    // The start of the header at the top is not enough.
    nvs.clear();
    content = std::string(header) + ",C1(mA),C2(U2),C3(U3),C4(U4)\r\n";
    assert(headersOf(entry) == 1);
    nvs.clear();
    content = std::string(header) + ",C1(mA),C2(U2)";
    assert(headersOf(entry) == 1);
    nvs.clear();
    content.clear();
    assert(headersOf(entry) == 1);

    // A new file has the header at the top.
    existing = false;
    lines.clear();
    call(entry);
    assert(lines.size() == 2 && headersOf(entry) == 0);
    // An older version made the file of the next month, with its own header.
    fakeNow += 30 * 86400;
    lines.clear();
    call(entry);
    assert(lines.size() == 2 && filename != entry.filename);
    fakeNow -= 30 * 86400;
    lines.clear();
    call(entry);
    assert(lines.size() == 2);
    nvsWrites = nvsOpens = 0;

    // A header that did not get into the file is written again.
    unit("A");
    writeLimit = 0;
    lines.clear();
    call(entry);
    assert(lines.size() == 1 && lines.front().rfind(header, 0) == 0 && nvsWrites == 0);
    writeLimit = SIZE_MAX;
    assert(headersOf(entry) == 1 && !nvsWrites);

    // NVS fails only on the middle write. Its return must not let the
    // following mA row inherit the A header.
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    unit("mA");
    assert(headersOf(entry) == 1);
    const auto first = lines.front();
    nvsBroken = true;
    unit("A");
    assert(headersOf(entry) == 1 && first != lines.front());
    nvsBroken = false;
    unit("mA");
    assert(headersOf(entry) == 1 && lines.front() == first);
    assert(headersOf(entry) == 0 && !nvsOpens);

    // If the latest header lies outside the search window, repeat it once.
    const auto row = lines.back() + "\r\n";
    for (unsigned i = 0; i < 64; ++i)
        content += row;
    assert(headersOf(entry) == 1 && headersOf(entry) == 0);
}

void checkShortWrites(const Role &entry)
{
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    writeLimit = 75; // A partial header spanning two recovery blocks.
    call(entry);
    assert(lines.size() == 1 && content.empty() && nvsWrites == 0);
    const std::string expectedHeader = lines.front() + "\r\n";
    writeLimit = expectedHeader.size() + 5;
    lines.clear();
    call(entry);
    assert(lines.size() == 2 && content == expectedHeader && !nvsWrites);
    writeLimit = SIZE_MAX;
    assert(headersOf(entry) == 0);
    const std::string row = lines.back() + "\r\n";
    assert(content == expectedHeader + row);
    const std::string complete = content;

    // A failed repair must leave the next append blocked until cleanup succeeds.
    failTruncate = true;
    writeLimit = 8;
    call(entry);
    assert(content == complete + row.substr(0, 8));
    lines.clear();
    writeLimit = SIZE_MAX;
    call(entry);
    assert(lines.empty() && content == complete + row.substr(0, 8));
    failTruncate = false;
    failRead = true;
    call(entry);
    assert(lines.empty() && content == complete + row.substr(0, 8));
    failRead = false;
    assert(headersOf(entry) == 1);
    assert(content == complete + expectedHeader + row);

    // The buffered write looked complete, but part of the header was lost at close.
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    loseOnClose = row.size() + 1;
    call(entry);
    assert(content.empty() && nvsWrites == 0);
    assert(headersOf(entry) == 1 && content == expectedHeader + row);

    // A row that was lost completely on close invalidates the warm size.
    loseOnClose = row.size();
    assert(headersOf(entry) == 0 && content == complete);
    assert(headersOf(entry) == 0 && content == complete + row);
}

void checkPositionLog(const Role &entry)
{
    reset();
    role(entry.channels, entry.averages, entry.parameters, entry.units);
    auto fix = positionSource.value;
    fix.latitude = 13.25;
    fix.longitude = 100.5;
    fix.speedCentiKnots = 419;
    fix.courseDeg = 82.9;
    positionSource.value.latitude = 15.2;
    positionSource.value.longitude = 102.3;
    positionSource.value.speedCentiKnots = 1080;
    positionSource.value.courseDeg = 95;
    headerMutation = true;
    entry.logPosition(fix);
    assert(lines.size() == 2 && closed && filename == entry.filename);
    checkRow("7.76,82,10.25,101.25,12.25,");
    assert(LastLat == 0 && LastLng == 0 && lastTimeStamp == 0);
    assert(requested == 1 && sensorCopies == 1 && gnssCopies == 0);

    // The tracker already advanced its history to this fix. Do not infer
    // a second speed from two identical points with zero elapsed time.
    reset();
    fix = positionSource.value;
    fix.speedCentiKnots = 216;
    fix.courseDeg = 81;
    LastLat = fix.latitude;
    LastLng = fix.longitude;
    lastTimeStamp = fakeNow;
    entry.logPosition(fix);
    assert(lines.back() == "2023-11-14 22:13:20,13.10000,100.20000,4.00,81");
    assert(gnssCopies == 0);

    // Logging another role must leave the previous tracker report intact.
    LastLat = 13.0998;
    lastTimeStamp = fakeNow - 20;
    entry.logPosition(fix);
    assert(lines.back() == "2023-11-14 22:13:20,13.10000,100.20000,4.00,81");
    assert(LastLat == 13.0998 && LastLng == 100.2 && lastTimeStamp == fakeNow - 20);

    fix.motionValid = false;
    entry.logPosition(fix);
    assert(lines.back() == "2023-11-14 22:13:20,13.10000,100.20000,,");
    assert(LastLat == 13.0998 && LastLng == 100.2 && lastTimeStamp == fakeNow - 20);

    // A fixed station stays still even while the receiver moves.
    reset();
    positionSource.value.speedCentiKnots = 54;
    call(entry);
    checkRow("0.00,0");
    assert(gnssCopies == 0 && lastTimeStamp == 0);

    reset();
    fix = positionSource.value;
    fix.timeValid = fix.dateValid = true;
    fix.date = 141123;
    fix.time = 22150012;
    entry.logPosition(fix);
    assert(!makeTimeCalls && !synced && !rtcWrites && fakeNow == 1700000000);
    assert(gnssCopies == 0);

    // A silent receiver retains its last committed date and time. Repeated
    // fixed-position logs must follow the running clock, never that snapshot.
    reset();
    fix.valid = fix.motionValid = false;
    positionSource.value = fix;
    fakeNow = 1700000160;
    call(entry);
    assert(lines.back().rfind("2023-11-14 22:16:00,", 0) == 0);
    fakeNow += 60;
    call(entry);
    assert(lines.back().rfind("2023-11-14 22:17:00,", 0) == 0);
    assert(!makeTimeCalls && !synced && !rtcWrites && fakeNow == 1700000220);
}

void checkWeather()
{
    reset();
    fw::wx::Binding fields[WX_SENSOR_NUM]{};
    fields[0] = {1, false};
    fields[1] = {1, true};
    fields[2] = {2, true};
    fields[3] = {2, false};
    fields[4] = {3, true};
    fields[5] = {3, true};
    fields[6] = {6, false};
    fields[7] = {4, true};
    fields[8] = {5, false};
    fields[9] = {6, false};
    fw::storage::WeatherColumns columns{};
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        std::snprintf(columns.units[i], sizeof(columns.units[i]), "u%u", i);
    columns.shortAverage = 1 << 1;

    auto samples = published;
    auto station = positionSource.value;
    station.latitude = 13.25;
    station.longitude = 100.5;
    station.speedCentiKnots = 419;
    station.courseDeg = 82.9;
    fw::storage::WeatherLog report{samples, station, fields, WX_SENSOR_NUM, columns};
    headerMutation = true;
    mutateMetadata();
    logWeather(report);
    assert(filename == "/wx_112023.csv");
    assert(lines.size() == 2 && closed);
    assert(lines[0] == std::string(header) + ",Wind Course(u0),Wind Speed(u0),Wind Gust(u1),Temperature(u1),Rain 1hr(u2),Rain 24hr(u2),Rain Midnight(u5),Humidity(u3),Barometric(u4),Luminosity(u5)");
    checkRow("7.76,82,100.25,100.25,11.25,101.25,12.25,12.25,105.25,,104.25,105.25");
    assert(LastLat == 0 && LastLng == 0 && lastTimeStamp == 0);
    assert(requested == 0 && sensorCopies == 0 && gnssCopies == 0);

    reset();
    samples.revision = 0;
    logWeather(report);
    checkRow("7.76,82,,,,,,,,,,");
    samples = published;

    // The averaged bit decides, not averagedMs: an average stored at
    // millis() == 0 is used, a timestamp without the bit is not.
    reset();
    samples.value.averaged = uint16_t((samples.value.averaged & ~1u) | (1u << 2));
    logWeather(report);
    checkRow("7.76,82,10.25,10.25,11.25,101.25,102.25,102.25,105.25,,104.25,105.25");
    samples = published;

    reset();
    station.speedCentiKnots = 216;
    station.courseDeg = 81;
    LastLat = 3;
    LastLng = 4;
    lastTimeStamp = 5;
    logWeather(report);
    checkRow("4.00,81,100.25,100.25,11.25,101.25,12.25,12.25,105.25,,104.25,105.25");
    assert(LastLat == 3 && LastLng == 4 && lastTimeStamp == 5);

    reset();
    station = fw::position::fixed(13.25, 100.5, 0);
    logWeather(report);
    checkRow("0.00,0,100.25,100.25,11.25,101.25,12.25,12.25,105.25,,104.25,105.25");

    // A GNSS station without a current motion reading: empty speed and
    // course cells, same column count.
    reset();
    auto moving = positionSource.value;
    moving.motionValid = false;
    const fw::storage::WeatherLog unknown{samples, moving, fields, WX_SENSOR_NUM, columns};
    logWeather(unknown);
    assert(lines.back() == "2023-11-14 22:13:20,13.10000,100.20000,,,100.25,100.25,11.25,101.25,"
                           "12.25,12.25,105.25,,104.25,105.25");
    assert(LastLat == 0 && LastLng == 0 && lastTimeStamp == 0);

    reset();
    station = positionSource.value;
    station.timeValid = station.dateValid = true;
    station.valid = station.motionValid = false;
    station.date = 141123;
    station.time = 22150012;
    fakeNow = 1700000160;
    logWeather(report);
    assert(lines.back().rfind("2023-11-14 22:16:00,", 0) == 0);
    assert(!makeTimeCalls && !synced && !rtcWrites && fakeNow == 1700000160);
}

void simpleWeather()
{
    const fw::wx::Binding fields[WX_SENSOR_NUM] = {{1, false}, {2, true}};
    const fw::storage::WeatherColumns columns{};
    const auto station = fw::position::fixed(13.25, 100.5, 0);
    logWeather({published, station, fields, WX_SENSOR_NUM, columns});
}

// Without LOG_FLASH, the default, the same lines go to the RAM store only.
// A format frees the file descriptors: the row is left out of the flash and stays in RAM.
void checkFormat()
{
    using fw::storage::LogKind;
    auto &store = fw::storage::logStore();
    store.clear();
    reset();
    {
        const auto format = fw::storage::FlashClaim::take();
        assert(format);
        simpleWeather();
        assert(fileCalls == 0 && lines.empty() && store.stats().rows[unsigned(LogKind::Weather)] == 1);
    }
    simpleWeather();
    assert(fileCalls > 0 && lines.size() == 2 && !volumeHeld());
}

void checkRamOnly()
{
    using fw::storage::LogKind;
    auto &store = fw::storage::logStore();
    const auto stored = [&](LogKind kind) {
        std::vector<std::string> out;
        char line[fw::storage::logLineCapacity];
        auto cursor = store.open(kind);
        while (const size_t length = store.next(cursor, line))
        {
            assert(length > 2 && !std::strcmp(line + length - 2, "\r\n"));
            out.emplace_back(line, length - 2);
        }
        return out;
    };

    for (unsigned kind = 0; kind < fw::storage::logKindCount; ++kind)
    {
        const auto write = [&] {
            if (LogKind(kind) == LogKind::Weather)
                return simpleWeather();
            const Role &entry = roles[kind];
            role(entry.channels, entry.averages, entry.parameters, entry.units);
            call(entry);
        };
        store.clear();
        reset();
        write();
        assert(lines.size() == 2 && stored(LogKind(kind)) == lines);
        const auto expected = lines;

        // Every other bit set, as an AT command may do.
        store.clear();
        reset();
        config.log = uint16_t(~LOG_FLASH);
        write();
        assert(fileCalls == 0 && lines.empty() && !closed);
        assert(stored(LogKind(kind)) == expected);

        // A settings edit in progress keeps the last choice.
        reset();
        settingsBusy = true;
        write();
        assert(fileCalls == 0 && store.stats().rows[kind] == 2);
    }
    // The store holds the rows even when the file cannot be opened.
    store.clear();
    reset();
    failOpen = true;
    simpleWeather();
    assert(fileCalls == 2 && lines.empty() && stored(LogKind::Weather).size() == 2);
    assert(logErrors == 0);
}

// No memory for the store: report it once and still write a selected file.
void checkNoMemory()
{
    // No memory for the text of the line: neither store nor file, but counted.
    reset();
    failNew = true;
    simpleWeather();
    failNew = false;
    assert(lines.empty() && fw::storage::logStore().stats().unallocated == 1);

    heapMock.psram = heapMock.internal = false;
    for (int i = 0; i < 3; ++i)
    {
        reset();
        if (i)
            config.log = 0;
        simpleWeather();
        assert(lines.size() == (i ? 0 : 2) && logErrors == 1);
        assert(LastLat == 0 && lastTimeStamp == 0);
    }
    assert(heapMock.internalCalls == 1 && fw::storage::logStore().stats().unallocated == 4);

    fakeMillis += fw::storage::LogStore::retryMs;
    heapMock.internal = true;
    simpleWeather();
    assert(fw::storage::logStore().stats().rows[size_t(fw::storage::LogKind::Weather)] == 1 && logErrors == 1);
    logErrors = 0;
    fw::storage::logStore().clear();
}

} // namespace

fw::settings::Edit::Edit(bool)
{
    locked_ = mutexAvailable && !settingsBusy;
    assert(!settingsLocked);
    settingsLocked = locked_;
}
fw::settings::Edit::~Edit()
{
    settingsLocked = false;
}
bool fw::settings::editsAvailable() { return mutexAvailable; }

uint32_t fw::sensor::requestedInputsVersion()
{
    assert(settingsLocked || !mutexAvailable);
    ++requested;
    return expectedVersion;
}

ReadStatus fw::sensor::copyCurrent(SensorSnapshot &out, uint32_t version)
{
    assert(!settingsLocked);
    ++sensorCopies;
    if (sensorStatus != ReadStatus::Ok)
        return sensorStatus;
    if (version != published.value.inputsVersion)
        return ReadStatus::ConfigChanged;
    out = published;
    out.value.visible = published.value.current(millis());
    return ReadStatus::Ok;
}

ReadStatus fw::gnss::copyLatest(PositionSnapshot &out)
{
    assert(!settingsLocked);
    ++gnssCopies;
    if (gnssStatus == ReadStatus::Ok)
        out = positionSource;
    return gnssStatus;
}

extern "C" time_t __wrap_time(time_t *out)
{
    assert(!settingsLocked);
    if (out)
        *out = fakeNow;
    return fakeNow;
}

extern "C" int __wrap_settimeofday(const struct timeval *tv, const timezone *)
{
    assert(!settingsLocked);
    fakeNow = tv->tv_sec;
    return 0;
}

bool getLocalTime(struct tm *out, unsigned wait)
{
    assert(!settingsLocked && wait == 100);
    return gmtime_r(&fakeNow, out) != nullptr;
}

time_t makeTime(tmElements_t &value)
{
    assert(!settingsLocked);
    ++makeTimeCalls;
    decoded.Year = value.Year;
    decoded.Month = value.Month;
    decoded.Day = value.Day;
    decoded.Hour = value.Hour;
    decoded.Minute = value.Minute;
    decoded.Second = value.Second;
    struct tm calendar{};
    calendar.tm_year = value.Year + 70;
    calendar.tm_mon = value.Month - 1;
    calendar.tm_mday = value.Day;
    calendar.tm_hour = value.Hour;
    calendar.tm_min = value.Minute;
    calendar.tm_sec = value.Second;
    return timegm(&calendar);
}

void setTime(time_t value)
{
    assert(!settingsLocked);
    synced = value;
}

#if FW_HAS_PCF85063
bool fw::board::keepTime()
{
    assert(!settingsLocked);
    ++rtcWrites;
    return true;
}
#endif

unsigned long millis() { return fakeMillis; }

bool MockFS::exists(const char *path)
{
    assert(volumeHeld());
    ++fileCalls;
    assert(!settingsLocked);
    filename = path;
    return existing;
}

File MockFS::open(const char *path, const char *mode)
{
    assert(volumeHeld());
    ++fileCalls;
    assert(!settingsLocked && filename == path && (!std::strcmp(mode, "a") || !std::strcmp(mode, "r")));
    if (!failOpen && !std::strcmp(mode, "a"))
    {
        if (!existing)
            content.clear();
        existing = true;
    }
    return {!failOpen};
}

extern "C" int __wrap_truncate(const char *path, off_t length)
{
    assert(!settingsLocked && path == std::string("/littlefs") + filename);
    assert(length >= 0 && size_t(length) < content.size());
    if (failTruncate)
        return -1;
    content.resize(size_t(length));
    return 0;
}

size_t File::size() const { return content.size(); }
bool File::seek(size_t offset)
{
    at = offset;
    return at <= content.size();
}

size_t File::read(uint8_t *data, size_t size)
{
    if (failRead)
        return 0;
    const size_t length = content.copy(reinterpret_cast<char *>(data), size, at);
    at += length;
    return length;
}

esp_err_t nvs_open(const char *space, nvs_open_mode_t, nvs_handle_t *out)
{
    assert(!settingsLocked && !std::strcmp(space, "log"));
    ++nvsOpens;
    *out = 1;
    return nvsBroken ? -1 : ESP_OK;
}

esp_err_t nvs_get_u32(nvs_handle_t, const char *key, uint32_t *out)
{
    const auto found = nvs.find(key);
    if (found == nvs.end())
        return -1;
    *out = found->second;
    return ESP_OK;
}

esp_err_t nvs_set_u32(nvs_handle_t, const char *key, uint32_t value)
{
    assert(closed); // The file has the header first.
    nvs[key] = value;
    ++nvsWrites;
    return ESP_OK;
}

esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
void nvs_close(nvs_handle_t) {}

// Every write is one complete line.
size_t File::write(const uint8_t *data, size_t size)
{
    assert(volumeHeld());
    assert(!settingsLocked && size > 2);
    const std::string text(reinterpret_cast<const char *>(data), size);
    assert(text.find("\r\n") == size - 2 && text.find('\0') == std::string::npos);
    lines.push_back(text.substr(0, size - 2));
    const size_t accepted = std::min(writeLimit, size);
    content.append(text, 0, accepted);
    writeLimit -= accepted;
    if (accepted != size)
        return accepted;
    if (headerMutation)
    {
        headerMutation = false;
        mutateMetadata();
    }
    return size;
}

void File::close()
{
    assert(volumeHeld());
    assert(!settingsLocked);
    if (loseOnClose)
    {
        assert(content.size() >= loseOnClose);
        content.resize(content.size() - loseOnClose);
        loseOnClose = 0;
    }
    closed = true;
}

int main(int argc, char **)
{
    if (argc > 1)
    {
        for (const auto &entry : roles)
            checkRestart(entry);
        return 0;
    }
    checkNoMemory();
    for (const auto &entry : roles)
    {
        checkTelemetry(entry);
        checkHeaders(entry);
        checkShortWrites(entry);
        checkPositionLog(entry);
    }
    checkWeather();
    checkRamOnly();
    checkFormat();
    std::puts("snapshot logger passed");
}
