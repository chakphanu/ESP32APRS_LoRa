#include "storage/log.h"
#include "app/memory_ledger.h"

#include <Arduino.h>
#include "main.h"
#include "aprs/position.h"
#include "config_persistence.h"
#include "gnss/clock.h"
#include "log_format.h"
#include "parse_aprs.h"
#include "position/gnss.h"
#include "storage/log_store.h"
#include <TinyGPS++.h>
#include <LITTLEFS.h>
#include <nvs.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include <new>

namespace {

using fw::data::ReadStatus;
using fw::position::PositionData;
using fw::sensor::SensorSnapshot;
using fw::storage::LogKind;
using fw::storage::TelemetryColumns;

// The time now, after a look at the receiver.
time_t syncClock(const PositionData &gnss)
{
    if (gnss.timeValid)
    {
        // Decode the committed receiver date/time like TinyGPS++.
        tmElements_t utc{};
        utc.Year = gnss.year() - 1970;
        utc.Month = gnss.month();
        utc.Day = gnss.day();
        utc.Hour = gnss.hour();
        utc.Minute = gnss.minute();
        utc.Second = gnss.second();
        fw::gnss::syncClock(utc);
    }
    return time(nullptr);
}

// Without a current speed/course reading (motionValid false) the receiver
// gives no motion: speed and course keep the caller's values. The position
// history advances either way.
void updateMotion(const PositionData &gnss, time_t nowTime,
                  double &speed, double &course)
{
    if (lastTimeStamp == 0)
        lastTimeStamp = nowTime;
    time_t tdiff = nowTime - lastTimeStamp;
    const double spd = gnss.speedKmh();
    if (gnss.motionValid && spd < 5)
    {
        double dist = TinyGPSPlus::distanceBetween(LastLng, LastLat, gnss.longitude, gnss.latitude);
        course = aprsParse.direction(LastLng, LastLat, gnss.longitude, gnss.latitude);
        if (dist > 50.0F)
            dist = 0;
        if (tdiff > 10 && (nowTime > lastTimeStamp))
            speed = dist / ((double)tdiff / 3600);
        else
            speed = 0.0F;

        if (speed > 5)
        {
            speed = spd;
            course = gnss.courseDeg;
        }
    }
    LastLat = gnss.latitude;
    LastLng = gnss.longitude;
    lastTimeStamp = nowTime;
}

// The last column plan captured for one log file. Each role owns one; all
// writers run in taskAPRS.
struct TelemetryPlan {
    TelemetryColumns columns;
    uint32_t inputsVersion;
    bool captured;
};

TelemetryPlan trackerPlan{};
TelemetryPlan igatePlan{};
TelemetryPlan digiPlan{};

static_assert(fw::storage::logHeaderCapacity <= fw::storage::logHeaderLimit(LogKind::Weather) &&
                  fw::storage::logRowCapacity <= fw::storage::logLineCapacity,
              "The store must take every formatted line");

// One header and one row, written by taskAPRS only and reused by every log.
struct Workspace {
    char header[fw::storage::logHeaderCapacity];
    char row[fw::storage::logRowCapacity];
};

// Allocated by the first row and kept for the boot, so a board that never logs
// pays nothing. Null when the allocation failed: the row is counted as dropped
// and a later one tries again.
Workspace *workspace()
{
    static Workspace *lines = nullptr;
    if (!lines)
    {
        lines = new (std::nothrow) Workspace;
        fw::memory::noteBlock("Log line buffer", lines, sizeof(Workspace));
    }
    if (!lines)
        fw::storage::logStore().countUnallocated();
    return lines;
}

// LOG_FLASH as last read outside a settings edit.
bool flashSelected()
{
    static bool selected = false;
    const fw::settings::Read read;
    if (read || !fw::settings::editsAvailable())
        selected = (config.log & LOG_FLASH) != 0;
    return selected;
}

constexpr char nvsSpace[] = "log";

// Of the file name and the header, so that a file of another month is another one.
uint32_t hashOf(const char *name, const char *header, size_t length)
{
    uint32_t hash = 2166136261u; // FNV-1a
    const auto add = [&hash](char c) { hash = (hash ^ uint8_t(c)) * 16777619u; };
    for (; *name; ++name)
        add(*name);
    for (size_t i = 0; i < length; ++i)
        add(header[i]);
    return hash;
}

bool startsWith(const char *name, const char *header, size_t length)
{
    File file = LITTLEFS.open(name, "r");
    if (!file)
        return false;
    char part[64];
    for (size_t at = 0; at < length;)
    {
        const size_t size = std::min(sizeof(part), length - at);
        if (file.read(reinterpret_cast<uint8_t *>(part), size) != size || std::memcmp(part, header + at, size))
            return false;
        at += size;
    }
    return true;
}

// Whether the last header in the file is this one, so that a row can follow. NVS has the hash
// of the last header of each kind: the file of a month is too long to search it, and the RAM
// does not outlast a deep sleep. An older version wrote a header only at the top.
bool underHeader(const char *name, LogKind kind, const char *header, size_t length)
{
    nvs_handle_t flash;
    uint32_t last;
    if (nvs_open(nvsSpace, NVS_READONLY, &flash) == ESP_OK)
    {
        const bool known = nvs_get_u32(flash, fw::storage::logName(kind), &last) == ESP_OK;
        nvs_close(flash);
        if (known)
            return last == hashOf(name, header, length);
    }
    return startsWith(name, header, length);
}

// After the header is in the file: without power in between there is one header too many.
void rememberHeader(const char *name, LogKind kind, const char *header, size_t length)
{
    nvs_handle_t flash;
    if (nvs_open(nvsSpace, NVS_READWRITE, &flash) != ESP_OK)
        return;
    const uint32_t hash = hashOf(name, header, length);
    uint32_t last;
    if ((nvs_get_u32(flash, fw::storage::logName(kind), &last) != ESP_OK || last != hash) &&
        nvs_set_u32(flash, fw::storage::logName(kind), hash) == ESP_OK)
        nvs_commit(flash);
    nvs_close(flash);
}

// An interrupted append can leave part of a line, including after a reset.
// Inspect at most the longest line. Never guess a boundary after a read error.
bool recoverLogEnd(const char *name, size_t &length, bool &repaired)
{
    File file = LITTLEFS.open(name, "r");
    if (!file)
        return false;
    const size_t size = file.size();
    constexpr size_t limit = std::max(fw::storage::logHeaderCapacity, fw::storage::logRowCapacity);
    const size_t lower = size > limit ? size - limit : 0;
    uint8_t block[64];
    length = size;
    while (length > lower)
    {
        const size_t count = std::min(sizeof(block), length - lower);
        if (!file.seek(length - count) || file.read(block, count) != count)
            return false;
        size_t i = count;
        while (i && block[i - 1] != '\n')
            --i;
        length -= count - i;
        if (i)
            break;
    }
    if (length == size)
        return true;
    if (length == lower && lower)
        return false;
    file.close();

    // Arduino File has no truncate. LittleFS provides it through its VFS mount.
    const char *mount = LITTLEFS.mountpoint();
    char path[64];
    const int n = mount ? std::snprintf(path, sizeof(path), "%s%s", mount, name) : -1;
    if (n <= 0 || size_t(n) >= sizeof(path) || ::truncate(path, length) != 0)
        return false;
    repaired = true;
    return true;
}

void appendFile(const char *name, LogKind kind, const Workspace &lines, size_t headerLength, size_t rowLength)
{
    size_t before = 0;
    bool repaired = false;
    if (LITTLEFS.exists(name) && !recoverLogEnd(name, before, repaired))
        return;
    // After recovery the previous writer might not have committed its header to NVS.
    const bool header = !before || repaired || !underHeader(name, kind, lines.header, headerLength);
    File f = LITTLEFS.open(name, "a");
    if (!f || f.size() != before)
        return;
    const bool ready = !header || f.write(reinterpret_cast<const uint8_t *>(lines.header), headerLength) == headerLength;
    const bool complete = ready && f.write(reinterpret_cast<const uint8_t *>(lines.row), rowLength) == rowLength;
    f.close();

    // Buffered writes can fail only at close. Remember a complete header even
    // if the following row was short; never put a new row after a torn line.
    if (header || !complete)
    {
        size_t end = 0;
        if (!recoverLogEnd(name, end, repaired))
            return;
        if (header && ready && end >= before + headerLength)
            rememberHeader(name, kind, lines.header, headerLength);
    }
}

// Without memory for the store the row is dropped there, and the caller goes
// on as usual. The file does not depend on the store.
void keepRow(LogKind kind, const struct tm &time, const Workspace &lines,
             size_t headerLength, size_t rowLength)
{
    const char *name = fw::storage::logName(kind);
    if (!headerLength || !rowLength)
    {
        log_e("Log row for %s does not fit", name);
        return;
    }
    static bool reported = false;
    const auto result = fw::storage::logStore().push(kind, lines.header, headerLength,
                                                     lines.row, rowLength, millis());
    const bool missing = result == fw::storage::LogStore::Result::NoMemory;
    if (missing && !reported)
        log_e("No memory for the RAM log");
    reported = missing;

    if (!flashSelected())
        return;
    char fileName[32];
    if (fw::storage::formatFileName(fileName, sizeof(fileName), name, time))
        appendFile(fileName, kind, lines, headerLength, rowLength);
}

void logTelemetry(TelemetryPlan &plan, LogKind kind,
                  const uint8_t (&channels)[5], const bool (&averages)[5],
                  const char (&parameters)[5][10],
                  const PositionData &row)
{
    {
        // While the settings are being edited the row is still written with
        // the last captured plan. Only a log that never captured one skips it.
        const fw::settings::Read read;
        if (read || !fw::settings::editsAvailable())
        {
            auto &columns = plan.columns;
            std::memcpy(columns.channels, channels, sizeof(columns.channels));
            std::memcpy(columns.averages, averages, sizeof(columns.averages));
            std::memcpy(columns.parameters, parameters, sizeof(columns.parameters));
            std::memset(columns.units, 0, sizeof(columns.units));
            for (unsigned i = 0; i < 5; ++i)
                if (channels[i] > 0 && channels[i] <= SENSOR_NUMBER)
                    std::memcpy(columns.units[i], config.sensor[channels[i] - 1].unit, sizeof(columns.units[i]));
            columns.thousandths = fw::sensor::thousandthRows(config.sensor);
            plan.inputsVersion = fw::sensor::requestedInputsVersion();
            plan.captured = true;
        }
    }
    if (!plan.captured)
        return;
    const TelemetryColumns &columns = plan.columns;

    SensorSnapshot snapshot;
    const bool available = fw::sensor::copyCurrent(snapshot, plan.inputsVersion) == ReadStatus::Ok;
    fw::position::PositionSnapshot gnss{};
    auto gnssStatus = ReadStatus::Ok;
    const PositionData *fix = &row;
    if (row.source != fw::position::Source::Gnss)
    {
        gnssStatus = fw::gnss::copyLatest(gnss);
        fix = &gnss.value;
    }
    const time_t nowTime = syncClock(*fix);

    struct tm tmstruct;
    getLocalTime(&tmstruct, 100);

    // Before the first GNSS publication the parser's committed values are zero.
    // A contended read, however, must not overwrite an existing motion history.
    double speed = row.speedKmh();
    double course = row.courseDeg;
    if (gnssStatus == ReadStatus::Ok || gnssStatus == ReadStatus::Empty)
        updateMotion(*fix, nowTime, speed, course);

    Workspace *lines = workspace();
    if (!lines)
        return;
    const size_t headerLength =
        fw::storage::formatTelemetryHeader(lines->header, sizeof(lines->header), columns);
    const size_t rowLength = fw::storage::formatTelemetryRow(
        lines->row, sizeof(lines->row), {tmstruct, row, speed, course}, columns,
        available ? &snapshot.value : nullptr);
    keepRow(kind, tmstruct, *lines, headerLength, rowLength);
}

} // namespace

void logTracker(const fw::position::PositionData &row)
{
    logTelemetry(trackerPlan, LogKind::Tracker, config.trk_tlm_sensor, config.trk_tlm_avg,
                 config.trk_tlm_PARM, row);
}

void logIGate(const fw::position::PositionData &row)
{
    logTelemetry(igatePlan, LogKind::IGate, config.igate_tlm_sensor, config.igate_tlm_avg,
                 config.igate_tlm_PARM, row);
}

void logDigi(const fw::position::PositionData &row)
{
    logTelemetry(digiPlan, LogKind::Digi, config.digi_tlm_sensor, config.digi_tlm_avg,
                 config.digi_tlm_PARM, row);
}

void logWeather(const fw::storage::WeatherLog &report)
{
    time_t nowTime;
    if (report.gnssBusy)
        time(&nowTime);
    else
        nowTime = syncClock(report.gnss);
    struct tm tmstruct;
    getLocalTime(&tmstruct, 100);

    double speed = report.station.speedKmh();
    double course = report.station.courseDeg;
    if (!report.gnssBusy)
        updateMotion(report.gnss, nowTime, speed, course);

    Workspace *lines = workspace();
    if (!lines)
        return;
    const size_t headerLength =
        fw::storage::formatWeatherHeader(lines->header, sizeof(lines->header), report);
    const size_t rowLength = fw::storage::formatWeatherRow(
        lines->row, sizeof(lines->row), {tmstruct, report.station, speed, course}, report);
    keepRow(LogKind::Weather, tmstruct, *lines, headerLength, rowLength);
}
