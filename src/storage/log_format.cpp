#ifdef LOG_FILE
#include "log_format.h"
#include "main.h"
#include "weather/logger.h"
#include <cstring>

namespace fw::storage {
namespace {

using fw::position::PositionData;

constexpr char commonHeader[] = "dd/mm/yyyy h:m:s,Latitude,Longitude,Speed(kph),Course(\302\260)";

// A fixed station does not move. A receiver row has motion only while its
// speed/course is a current reading.
bool motionKnown(const PositionData &row)
{
    return row.source == fw::position::Source::Fixed || row.motionValid;
}

// Unknown motion leaves the speed and course cells empty; the column count
// stays the same.
void formatRow(char *data, const RowBase &base)
{
    const struct tm &tmstruct = base.time;
    const double lat = base.position.latitude;
    const double lon = base.position.longitude;
    char datetime[30];
    sprintf(datetime, "%d-%02d-%02d %02d:%02d:%02d", (tmstruct.tm_year) + 1900, (tmstruct.tm_mon) + 1, tmstruct.tm_mday, tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
    if (motionKnown(base.position))
        sprintf(data, "%s,%0.5f,%0.5f,%0.2f,%d", datetime, lat, lon, base.speed, (int)base.course);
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

size_t weatherFieldCount(const WeatherLog &report)
{
    return report.fieldCount < WX_SENSOR_NUM ? report.fieldCount : WX_SENSOR_NUM;
}

} // namespace

void formatFileName(char *name, const char *prefix, const struct tm &time)
{
    sprintf(name, "/%s_%02d%d.csv", prefix, (time.tm_mon) + 1, (time.tm_year) + 1900);
}

String telemetryHeader(const TelemetryColumns &columns)
{
    String col = commonHeader;
    for (int i = 0; i < 5; i++)
    {
        if (columns.channels[i] > 0)
            col += "," + String(columns.parameters[i]) + "(" + String(columns.units[i]) + ")";
    }
    return col;
}

String weatherHeader(const WeatherLog &report)
{
    const size_t count = weatherFieldCount(report);
    String col = commonHeader;
    for (size_t i = 0; i < count; i++)
    {
        unsigned channel = report.fields[i].channel;
        if (channel > 0 && channel <= SENSOR_NUMBER)
            col += "," + String(WX_SENSOR[i]) + "(" + String(report.columns.units[channel - 1]) + ")";
    }
    return col;
}

void formatTelemetryRow(char *data, const RowBase &base, const TelemetryColumns &columns,
                        const fw::sensor::Readings *readings)
{
    formatRow(data, base);
    for (int i = 0; i < 5; i++)
    {
        if (columns.channels[i] == 0)
            continue;
        const unsigned row = columns.channels[i] - 1;
        const bool valid = readings && readings->valid(row);
        double val = 0;
        if (valid)
        {
            const auto &observation = readings->rows[row];
            val = columns.averages[i] && observation.averagedMs > 0
                ? observation.average : observation.sample;
        }
        appendCell(data, valid, val);
    }
}

void formatWeatherRow(char *data, const RowBase &base, const WeatherLog &report)
{
    const size_t count = weatherFieldCount(report);
    formatRow(data, base);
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
}

} // namespace fw::storage
#endif // LOG_FILE
