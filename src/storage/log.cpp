#include "storage/log.h"

#ifdef LOG_FILE
#include <Arduino.h>
#include "main.h"
#include "aprs/position.h"
#include "config_persistence.h"
#include "log_format.h"
#include "parse_aprs.h"
#include "position/gnss.h"
#include <TinyGPS++.h>
#include <TimeLib.h>
#include <sys/time.h>
#include <LITTLEFS.h>
#include <cstring>
#include <new>
#ifdef PCF85063
#include "pcf85063.h"
#endif

namespace {

using fw::data::ReadStatus;
using fw::position::PositionData;
using fw::sensor::SensorSnapshot;
using fw::storage::TelemetryColumns;

time_t syncClock(const PositionData &gnss, float timeZone)
{
    time_t nowTime;
    if (gnss.timeValid)
    {
        // Decode the committed receiver date/time like TinyGPS++.
        tmElements_t timeinfo;
        timeinfo.Year = gnss.year() - 1970;
        timeinfo.Month = gnss.month();
        timeinfo.Day = gnss.day();
        timeinfo.Hour = gnss.hour();
        timeinfo.Minute = gnss.minute();
        timeinfo.Second = gnss.second();
        time_t timeGps = makeTime(timeinfo) + timeZone * SECS_PER_HOUR;
        time(&nowTime);
        int tdiff = abs(timeGps - nowTime);
        if (timeGps > 1700000000 && tdiff > 2)
        {
            nowTime = timeGps;
            setTime(nowTime);
            time_t rtc = nowTime - (time_t)(timeZone * (float)SECS_PER_HOUR);
            timeval tv = {rtc, 0};
            timezone tz = {(int)(timeZone * (float)SECS_PER_HOUR), 0};
            settimeofday(&tv, &tz);
#ifdef PCF85063
            pcf85063SaveSystemTime();
#endif
        }
    }
    else
    {
        time(&nowTime);
    }
    return nowTime;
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

// One header and one row, written by taskAPRS only and reused by every log.
struct Workspace {
    char header[fw::storage::logHeaderCapacity];
    char row[fw::storage::logRowCapacity];
};

// Allocated by the first row and kept for the boot, so a board that never logs
// pays nothing. Null when the allocation failed; a later row tries again.
Workspace *workspace()
{
    static Workspace *lines = nullptr;
    if (!lines)
        lines = new (std::nothrow) Workspace;
    return lines;
}

void appendFile(const char *name, const Workspace &lines, size_t headerLength, size_t rowLength)
{
    if (!headerLength || !rowLength)
    {
        log_e("Log row for %s does not fit", name);
        return;
    }
    const bool header = !LITTLEFS.exists(name);
    File f = LITTLEFS.open(name, "a");
#ifdef DEBUG
    log_d("====== Writing to data file =========");
    log_d("Open File %s", name);
#endif
    if (!f)
    {
#ifdef DEBUG
        log_d("Data file open failed");
#endif
        return;
    }
    if (header)
        f.write(reinterpret_cast<const uint8_t *>(lines.header), headerLength);
    f.write(reinterpret_cast<const uint8_t *>(lines.row), rowLength);
    f.close();
#ifdef DEBUG
    log_d("Data file updated");
#endif
}

void logTelemetry(TelemetryPlan &plan, const char *prefix,
                  const uint8_t (&channels)[5], const bool (&averages)[5],
                  const char (&parameters)[5][10], const char (&units)[5][8],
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
            std::memcpy(columns.units, units, sizeof(columns.units));
            columns.timeZone = config.timeZone;
            plan.inputsVersion = fw::sensor::requestedInputsVersion();
            plan.captured = true;
        }
    }
    if (!plan.captured)
        return;
    const TelemetryColumns &columns = plan.columns;

    SensorSnapshot snapshot;
    const bool available = fw::sensor::copyLatest(snapshot, plan.inputsVersion) == ReadStatus::Ok;
    fw::position::PositionSnapshot gnss{};
    auto gnssStatus = ReadStatus::Ok;
    const PositionData *fix = &row;
    if (row.source != fw::position::Source::Gnss)
    {
        gnssStatus = fw::gnss::copyLatest(gnss);
        fix = &gnss.value;
    }
    const time_t nowTime = syncClock(*fix, columns.timeZone);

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
    char fileName[32];
    fw::storage::formatFileName(fileName, sizeof(fileName), prefix, tmstruct);
    const size_t headerLength =
        fw::storage::formatTelemetryHeader(lines->header, sizeof(lines->header), columns);
    const size_t rowLength = fw::storage::formatTelemetryRow(
        lines->row, sizeof(lines->row), {tmstruct, row, speed, course}, columns,
        available ? &snapshot.value : nullptr);
    appendFile(fileName, *lines, headerLength, rowLength);
}

} // namespace

void logTracker(const fw::position::PositionData &row)
{
    logTelemetry(trackerPlan, "trk", config.trk_tlm_sensor, config.trk_tlm_avg,
                 config.trk_tlm_PARM, config.trk_tlm_UNIT, row);
}

void logIGate(const fw::position::PositionData &row)
{
    logTelemetry(igatePlan, "igate", config.igate_tlm_sensor, config.igate_tlm_avg,
                 config.igate_tlm_PARM, config.igate_tlm_UNIT, row);
}

void logDigi(const fw::position::PositionData &row)
{
    logTelemetry(digiPlan, "digi", config.digi_tlm_sensor, config.digi_tlm_avg,
                 config.digi_tlm_PARM, config.digi_tlm_UNIT, row);
}

void logWeather(const fw::storage::WeatherLog &report)
{
    time_t nowTime;
    if (report.gnssBusy)
        time(&nowTime);
    else
        nowTime = syncClock(report.gnss, report.columns.timeZone);
    struct tm tmstruct;
    getLocalTime(&tmstruct, 100);

    double speed = report.station.speedKmh();
    double course = report.station.courseDeg;
    if (!report.gnssBusy)
        updateMotion(report.gnss, nowTime, speed, course);

    Workspace *lines = workspace();
    if (!lines)
        return;
    char fileName[32];
    fw::storage::formatFileName(fileName, sizeof(fileName), "wx", tmstruct);
    const size_t headerLength =
        fw::storage::formatWeatherHeader(lines->header, sizeof(lines->header), report);
    const size_t rowLength = fw::storage::formatWeatherRow(
        lines->row, sizeof(lines->row), {tmstruct, report.station, speed, course}, report);
    appendFile(fileName, *lines, headerLength, rowLength);
}
#endif // LOG_FILE
