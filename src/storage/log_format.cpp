#ifdef LOG_FILE
#include "log_format.h"
#include "main.h"
#include "weather/logger.h"
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <stdlib_noniso.h>

namespace fw::storage {
namespace {

using fw::position::PositionData;

constexpr char commonHeader[] = "dd/mm/yyyy h:m:s,Latitude,Longitude,Speed(kph),Course(\302\260)";

// Appends text to a caller's buffer. The first text that does not fit clears
// the buffer and turns every later call into a no-op.
class Text {
    char *const out;
    const size_t capacity;
    size_t used = 0;
    bool fits;

    void fail()
    {
        fits = false;
        used = 0;
        if (capacity)
            out[0] = '\0';
    }

public:
    Text(char *out, size_t capacity) : out(out), capacity(capacity), fits(capacity > 0) {}

    __attribute__((format(printf, 2, 3))) void append(const char *format, ...)
    {
        if (!fits)
            return;
        va_list args;
        va_start(args, format);
        const int size = vsnprintf(out + used, capacity - used, format, args);
        va_end(args);
        if (size < 0 || size_t(size) >= capacity - used)
            fail();
        else
            used += size;
    }

    // Two or three decimals with the rounding of String(value, digits), which
    // differs from printf: 0.125 gives 0.13.
    void number(double value, bool thousandths)
    {
        if (!fits)
            return;
        // dtostrf takes no capacity, so find its length first.
        const unsigned digits = thousandths ? 3 : 2;
        size_t size = 3; // "nan", or "inf" for either sign.
        if (std::isfinite(value))
        {
            size = (value < 0 ? 3 : 2) + digits; // Sign, first digit, point, decimals.
            const double rounded = std::fabs(value) + (thousandths ? 1.0 / 2000.0 : 1.0 / 200.0);
            for (double power = 10; rounded >= power; power *= 10)
                ++size;
        }
        if (size >= capacity - used)
            return fail();
        dtostrf(value, 4, digits, out + used);
        used += size;
    }

    size_t length() const { return used; }

    size_t endLine()
    {
        append("\r\n");
        return used;
    }
};

// A fixed station does not move. A receiver row has motion only while its
// speed/course is a current reading.
bool motionKnown(const PositionData &row)
{
    return row.source == fw::position::Source::Fixed || row.motionValid;
}

// Unknown motion leaves the speed and course cells empty; the column count
// stays the same.
void appendBase(Text &text, const RowBase &base)
{
    const struct tm &time = base.time;
    text.append("%d-%02d-%02d %02d:%02d:%02d,%0.5f,%0.5f,", time.tm_year + 1900, time.tm_mon + 1,
                time.tm_mday, time.tm_hour, time.tm_min, time.tm_sec,
                double(base.position.latitude), double(base.position.longitude));
    if (motionKnown(base.position))
        text.append("%0.2f,%d", base.speed, (int)base.course);
    else
        text.append(",");
}

// One sensor column. A row without a valid value leaves the cell empty, never
// 0 or a stale value; the column count stays the same.
void appendCell(Text &text, bool valid, double value, bool thousandths)
{
    text.append(",");
    if (valid)
        text.number(value, thousandths);
}

// The settings may hold a full-width name without a terminator.
template <size_t N, size_t M>
void appendColumn(Text &text, const char (&name)[N], const char (&unit)[M])
{
    text.append(",%.*s(%.*s)", int(N), name, int(M), unit);
}

size_t weatherFieldCount(const WeatherLog &report)
{
    return report.fieldCount < WX_SENSOR_NUM ? report.fieldCount : WX_SENSOR_NUM;
}

} // namespace

size_t formatFileName(char *out, size_t capacity, const char *prefix, const struct tm &time)
{
    Text text(out, capacity);
    text.append("/%s_%02d%d.csv", prefix, time.tm_mon + 1, time.tm_year + 1900);
    return text.length();
}

size_t formatTelemetryHeader(char *out, size_t capacity, const TelemetryColumns &columns)
{
    Text text(out, capacity);
    text.append("%s", commonHeader);
    for (int i = 0; i < 5; i++)
    {
        if (columns.channels[i] > 0)
            appendColumn(text, columns.parameters[i], columns.units[i]);
    }
    return text.endLine();
}

size_t formatWeatherHeader(char *out, size_t capacity, const WeatherLog &report)
{
    Text text(out, capacity);
    text.append("%s", commonHeader);
    const size_t count = weatherFieldCount(report);
    for (size_t i = 0; i < count; i++)
    {
        unsigned channel = report.fields[i].channel;
        if (channel > 0 && channel <= SENSOR_NUMBER)
            appendColumn(text, WX_SENSOR[i], report.columns.units[channel - 1]);
    }
    return text.endLine();
}

size_t formatTelemetryRow(char *out, size_t capacity, const RowBase &base,
                          const TelemetryColumns &columns, const fw::sensor::Readings *readings)
{
    Text text(out, capacity);
    appendBase(text, base);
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
        appendCell(text, valid, val, columns.thousandths >> row & 1);
    }
    return text.endLine();
}

size_t formatWeatherRow(char *out, size_t capacity, const RowBase &base, const WeatherLog &report)
{
    Text text(out, capacity);
    appendBase(text, base);
    const size_t count = weatherFieldCount(report);
    for (size_t i = 0; i < count; i++)
    {
        const auto &field = report.fields[i];
        if (field.channel == 0 || field.channel > SENSOR_NUMBER)
            continue;
        double val = 0;
        const bool valid = report.sensors.revision != 0 &&
            fw::wx::logValue(report.sensors.value, field, report.columns.shortAverage, val) ==
                fw::wx::LogCell::Value;
        appendCell(text, valid, val, report.columns.thousandths >> (field.channel - 1u) & 1);
    }
    return text.endLine();
}

} // namespace fw::storage
#endif // LOG_FILE
