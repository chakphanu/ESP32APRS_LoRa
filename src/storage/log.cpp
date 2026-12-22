#include "storage/log.h"

#ifdef LOG_FILE
#include <Arduino.h>
#include "main.h"
#include "aprs/position.h"
#include "config_persistence.h"
#include "parse_aprs.h"
#include "position/gnss.h"
#include "weather/logger.h"
#include <TinyGPS++.h>
#include <TimeLib.h>
#include <sys/time.h>
#include <LITTLEFS.h>
#include <cstring>
#ifdef PCF85063
#include "pcf85063.h"
#endif

namespace {

using fw::data::ReadStatus;
using fw::position::PositionData;
using fw::sensor::SensorSnapshot;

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

constexpr char commonHeader[] = "dd/mm/yyyy h:m:s,Latitude,Longitude,Speed(kph),Course(\302\260)";

// A fixed station does not move. A receiver row has motion only while its
// speed/course is a current reading.
bool motionKnown(const PositionData &row)
{
    return row.source == fw::position::Source::Fixed || row.motionValid;
}

// Unknown motion leaves the speed and course cells empty; the column count
// stays the same.
void formatRow(char *data, const struct tm &tmstruct,
               double lat, double lon, bool known, double speed, double course)
{
    char datetime[30];
    sprintf(datetime, "%d-%02d-%02d %02d:%02d:%02d", (tmstruct.tm_year) + 1900, (tmstruct.tm_mon) + 1, tmstruct.tm_mday, tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
    if (known)
        sprintf(data, "%s,%0.5f,%0.5f,%0.2f,%d", datetime, lat, lon, speed, (int)course);
    else
        sprintf(data, "%s,%0.5f,%0.5f,,", datetime, lat, lon);
}

// One sensor column. A row without a valid value leaves the cell empty, never
// 0 or a stale value; the column count stays the same.
void appendCell(char *data, bool valid, double value)
{
    strcat(data, ",");
    if (valid)
        strcat(data, String(value, 2).c_str());
}

struct TelemetryColumns {
    uint8_t channels[5];
    bool averages[5];
    char parameters[5][10];
    char units[5][8];
    float timeZone;
};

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
    char dfName[30];
    sprintf(dfName, "/%s_%02d%d.csv", prefix, (tmstruct.tm_mon) + 1, (tmstruct.tm_year) + 1900);

    // Before the first GNSS publication the parser's committed values are zero.
    // A contended read, however, must not overwrite an existing motion history.
    double speed = row.speedKmh();
    double course = row.courseDeg;
    if (gnssStatus == ReadStatus::Ok || gnssStatus == ReadStatus::Empty)
        updateMotion(*fix, nowTime, speed, course);

    const bool header = !LITTLEFS.exists(dfName);
    File f = LITTLEFS.open(dfName, "a");
#ifdef DEBUG
    log_d("====== Writing to data file =========");
    log_d("Open File %s", dfName);
#endif
    if (!f)
    {
#ifdef DEBUG
        log_d("Data file open failed");
#endif
        return;
    }

    if (header)
    {
        String col = commonHeader;
        for (int i = 0; i < 5; i++)
        {
            if (columns.channels[i] > 0)
                col += "," + String(columns.parameters[i]) + "(" + String(columns.units[i]) + ")";
        }
        f.println(col);
    }

    char data[200];
    formatRow(data, tmstruct, row.latitude, row.longitude, motionKnown(row), speed, course);
    for (int i = 0; i < 5; i++)
    {
        if (columns.channels[i] == 0)
            continue;
        const unsigned row = columns.channels[i] - 1;
        const bool valid = available && snapshot.value.valid(row);
        double val = 0;
        if (valid)
        {
            const auto &observation = snapshot.value.rows[row];
            val = columns.averages[i] && observation.averagedMs > 0
                ? observation.average : observation.sample;
        }
        appendCell(data, valid, val);
    }
    f.println(data);
    f.close();
#ifdef DEBUG
    log_d("Data file updated");
#endif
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
    char dfName[30];
    sprintf(dfName, "/wx_%02d%d.csv", (tmstruct.tm_mon) + 1, (tmstruct.tm_year) + 1900);

    double speed = report.station.speedKmh();
    double course = report.station.courseDeg;
    if (!report.gnssBusy)
        updateMotion(report.gnss, nowTime, speed, course);

    const bool header = !LITTLEFS.exists(dfName);
    File f = LITTLEFS.open(dfName, "a");
#ifdef DEBUG
    log_d("====== Writing to data file =========");
    log_d("Open File %s", dfName);
#endif
    if (!f)
    {
#ifdef DEBUG
        log_d("Data file open failed");
#endif
        return;
    }

    const size_t count = report.fieldCount < WX_SENSOR_NUM ? report.fieldCount : WX_SENSOR_NUM;
    if (header)
    {
        String col = commonHeader;
        for (size_t i = 0; i < count; i++)
        {
            unsigned channel = report.fields[i].channel;
            if (channel > 0 && channel <= SENSOR_NUMBER)
                col += "," + String(WX_SENSOR[i]) + "(" + String(report.columns.units[channel - 1]) + ")";
        }
        f.println(col);
    }

    char data[500];
    formatRow(data, tmstruct, report.station.latitude, report.station.longitude,
              motionKnown(report.station), speed, course);
    for (size_t i = 0; i < count; i++)
    {
        const auto &field = report.fields[i];
        if (field.channel == 0 || field.channel > SENSOR_NUMBER)
            continue;
        double val = 0;
        const bool valid = report.sensors.revision != 0 &&
            fw::wx::logValue(report.sensors.value, field, report.columns.shortAverage, val) ==
                fw::wx::LogCell::Value;
        appendCell(data, valid, val);
    }
    f.println(data);
    f.close();
#ifdef DEBUG
    log_d("Data file updated");
#endif
}
#endif // LOG_FILE
