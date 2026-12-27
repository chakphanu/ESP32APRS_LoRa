#include <Arduino.h>
#include "log_format.h"
#include "storage/log_ring.h"
#include "main.h"
#include <cfloat>
#include <functional>
#include <vector>

using namespace fw::storage;
using fw::position::PositionData;
using fw::sensor::Readings;

static_assert(logHeaderCapacity <= logHeaderLimit(LogKind::Weather) && logRowCapacity <= logLineCapacity,
              "The ring must accept every line the formatter can produce");

namespace {

#define COMMON "dd/mm/yyyy h:m:s,Latitude,Longitude,Speed(kph),Course(\302\260)"
#define PREFIX "2026-03-04 05:06:07,13.25000,-100.50000,"

struct tm sampleTime()
{
    struct tm time{};
    time.tm_year = 126;
    time.tm_mon = 2;
    time.tm_mday = 4;
    time.tm_hour = 5;
    time.tm_min = 6;
    time.tm_sec = 7;
    return time;
}

const struct tm when = sampleTime();
const PositionData fixedAt = fw::position::fixed(13.25, -100.5, 0);
const PositionData fix = [] {
    auto value = fixedAt;
    value.source = fw::position::Source::Gnss;
    value.motionValid = true;
    value.speedCentiKnots = 419;
    value.courseDeg = 82.9;
    return value;
}();
const RowBase base{when, fix};

using Format = std::function<size_t(char *, size_t)>;

// The text at full capacity. Every smaller buffer must give 0 and an empty
// string; ASan catches a write past the exact-size heap block.
std::string format(const Format &write)
{
    std::vector<char> large(4096, '#');
    const size_t length = write(large.data(), large.size());
    assert(length > 0 && length == std::strlen(large.data()));
    for (size_t capacity = 0; capacity <= length + 1; ++capacity)
    {
        std::vector<char> small(capacity, '#');
        const size_t result = write(small.data(), capacity);
        if (capacity == length + 1)
            assert(result == length && !std::strcmp(small.data(), large.data()));
        else
            assert(result == 0 && (capacity == 0 || small[0] == '\0'));
    }
    return large.data();
}

std::string telemetryRow(const TelemetryColumns &columns, const Readings *readings,
                         const RowBase &row = base)
{
    return format([&](char *out, size_t capacity) {
        return formatTelemetryRow(out, capacity, row, columns, readings);
    });
}

Readings readingsOf(std::initializer_list<double> samples)
{
    Readings readings{};
    unsigned row = 0;
    for (double sample : samples)
    {
        readings.rows[row].sample = sample;
        readings.visible |= 1u << row++;
    }
    return readings;
}

void fileNames()
{
    char name[32];
    assert(formatFileName(name, sizeof(name), "trk", when) == 15);
    assert(!std::strcmp(name, "/trk_032026.csv"));
    assert(formatFileName(name, sizeof(name), "igate", when) == 17);
    assert(!std::strcmp(name, "/igate_032026.csv"));
    assert(formatFileName(name, 17, "igate", when) == 0 && name[0] == '\0');
}

void telemetryHeaders()
{
    TelemetryColumns columns{};
    const Format write = [&](char *out, size_t capacity) {
        return formatTelemetryHeader(out, capacity, columns);
    };
    assert(format(write) == COMMON "\r\n");
    columns.channels[1] = 3;
    std::strcpy(columns.parameters[1], "Temp%s");
    std::strcpy(columns.units[1], "C");
    columns.channels[4] = 200; // Out of range still owns a column.
    assert(format(write) == COMMON ",Temp%s(C),()\r\n");

    // Full-width names without a terminator stay inside their own field.
    std::memset(columns.channels, 1, sizeof(columns.channels));
    std::memset(columns.parameters, 'P', sizeof(columns.parameters));
    std::memset(columns.units, 'U', sizeof(columns.units));
    std::string expected = COMMON;
    for (int i = 0; i < 5; ++i)
        expected += ",PPPPPPPPPP(UUUUUUUUUU)";
    assert(format(write) == expected + "\r\n");
    assert(expected.size() + 3 <= logHeaderLimit(LogKind::Tracker));
}

void numbers()
{
    TelemetryColumns columns{};
    std::memset(columns.channels, 0, sizeof(columns.channels));
    columns.channels[0] = 1;
    const struct {
        double value;
        const char *text;
    } cases[] = {
        {0, "0.00"}, {-0.0, "0.00"}, {0.125, "0.13"}, {-0.125, "-0.13"}, {2.5, "2.50"},
        {9.994, "9.99"}, {9.995, "10.00"}, {-99.996, "-100.00"}, {0.001, "0.00"},
        {-0.001, "-0.00"}, {1013.25, "1013.25"}, {NAN, "nan"}, {INFINITY, "inf"},
        {-INFINITY, "inf"}, {1e9, "1000000000.00"},
    };
    for (const auto &entry : cases)
    {
        const Readings readings = readingsOf({entry.value});
        assert(telemetryRow(columns, &readings) == std::string(PREFIX "7.76,82,") + entry.text + "\r\n");
    }

    // Current and power have three digits after the point.
    const struct {
        double value;
        const char *text;
    } thousandths[] = {{0.150, "0.150"}, {0.0004, "0.000"}, {0.0005, "0.001"}, {-9.9996, "-10.000"},
                       {99.9994, "99.999"}, {NAN, "nan"}};
    columns.thousandths = 1;
    for (const auto &entry : thousandths)
    {
        const Readings readings = readingsOf({entry.value});
        assert(telemetryRow(columns, &readings) == std::string(PREFIX "7.76,82,") + entry.text + "\r\n");
    }
    columns.thousandths = 0xfffe;

    // A huge value is either whole or drops the row.
    for (double value : {DBL_MAX, -DBL_MAX, 1e200})
    {
        const Readings readings = readingsOf({value});
        const std::string text = telemetryRow(columns, &readings);
        assert(text.find('.', text.rfind(',')) == text.size() - 5);
    }
    const Readings huge = readingsOf({DBL_MAX, -DBL_MAX});
    columns.channels[1] = 2;
    char row[logRowCapacity];
    assert(formatTelemetryRow(row, sizeof(row), base, columns, &huge) == 0 && row[0] == '\0');
}

void telemetryRows()
{
    TelemetryColumns columns{};
    const Readings readings = [] {
        Readings value = readingsOf({1.5, 2.5, 3.5, 4.5});
        value.visible &= ~(1u << 3);
        value.rows[1].average = 20.5;
        value.rows[1].averagedMs = 1;
        value.rows[2].average = 30.5;
        return value;
    }();
    assert(telemetryRow(columns, &readings) == PREFIX "7.76,82\r\n");
    for (unsigned i = 0; i < 5; ++i)
    {
        columns.channels[i] = i + 1;
        columns.averages[i] = true;
    }
    // Average, sample without an average, invalid row, empty row.
    assert(telemetryRow(columns, &readings) == PREFIX "7.76,82,1.50,20.50,3.50,,\r\n");
    columns.averages[1] = false;
    columns.channels[4] = SENSOR_NUMBER + 1;
    assert(telemetryRow(columns, &readings) == PREFIX "7.76,82,1.50,2.50,3.50,,\r\n");
    assert(telemetryRow(columns, nullptr) == PREFIX "7.76,82,,,,,\r\n");

    // A receiver row has motion only while its reading is current.
    assert(telemetryRow(columns, nullptr, {when, fixedAt}) == PREFIX "0.00,0,,,,,\r\n");
    PositionData moving = fix;
    moving.motionValid = false;
    const RowBase still{when, moving};
    assert(telemetryRow(columns, nullptr, still) == PREFIX ",,,,,,\r\n");
    moving.motionValid = true;
    assert(telemetryRow(columns, nullptr, still) == PREFIX "7.76,82,,,,,\r\n");
}

void invalidTelemetryChannels()
{
    // A settings file may contain any byte. Every nonzero channel keeps its
    // column, but only a valid sensor may index the precision mask.
    TelemetryColumns columns{};
    columns.channels[0] = 33;
    columns.channels[1] = 1;
    columns.channels[2] = 255;
    columns.thousandths = 1;
    const Readings readings = readingsOf({1.125});
    assert(telemetryRow(columns, &readings) == PREFIX "7.76,82,,1.125,\r\n");
    assert(telemetryRow(columns, nullptr) == PREFIX "7.76,82,,,\r\n");
}

void weather()
{
    fw::sensor::SensorSnapshot sensors{};
    sensors.revision = 1;
    sensors.value.visible = 0xffff;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        sensors.value.rows[i].sample = -123456.785 - i;
    WeatherColumns columns{};
    std::memset(columns.units, 'u', sizeof(columns.units));
    fw::wx::Binding fields[WX_SENSOR_NUM + 1]{};
    WeatherLog report{sensors, fix, fields, WX_SENSOR_NUM, columns};
    const Format header = [&](char *out, size_t capacity) {
        return formatWeatherHeader(out, capacity, report);
    };
    const Format row = [&](char *out, size_t capacity) {
        return formatWeatherRow(out, capacity, base, report);
    };
    assert(format(header) == COMMON "\r\n");
    assert(format(row) == PREFIX "7.76,82\r\n");

    // The largest header and a full row fit the workspace sizes.
    std::string titles = COMMON;
    std::string cells = PREFIX "7.76,82";
    for (unsigned i = 0; i < WX_SENSOR_NUM; ++i)
    {
        fields[i] = {1, false};
        titles += std::string(",") + WX_SENSOR[i] + "(uuuuuuuuuuu)";
        cells += ",-123456.79";
    }
    assert(format(header) == titles + "\r\n" && titles.size() + 3 <= logHeaderCapacity);
    assert(format(row) == cells + "\r\n" && cells.size() + 3 <= logRowCapacity);

    // Disabled and out-of-range fields have no column; a count past the field
    // table is limited to it.
    fields[0].channel = 0;
    fields[1].channel = SENSOR_NUMBER + 1;
    fields[WX_SENSOR_NUM] = {1, false};
    const WeatherLog wide{sensors, fix, fields, WX_SENSOR_NUM + 1, columns};
    char line[logRowCapacity];
    assert(formatWeatherRow(line, sizeof(line), base, wide) == cells.size() + 2 - 2 * 11);

    sensors.revision = 0;
    assert(format(row) == PREFIX "7.76,82" + std::string(WX_SENSOR_NUM - 2, ',') + "\r\n");
}

// The task reuses one buffer: a short row after a long or a failed one must
// not keep any older text.
void reuse()
{
    char line[logRowCapacity];
    TelemetryColumns columns{};
    std::memset(columns.channels, 1, sizeof(columns.channels));
    const Readings large = readingsOf({1e80});
    assert(formatTelemetryRow(line, sizeof(line), base, columns, &large) > 400);
    assert(formatTelemetryRow(line, sizeof(line), base, columns, nullptr));
    assert(!std::strcmp(line, PREFIX "7.76,82,,,,,\r\n"));
    const Readings huge = readingsOf({1e300});
    assert(formatTelemetryRow(line, sizeof(line), base, columns, &huge) == 0 && !line[0]);
    assert(formatTelemetryRow(line, sizeof(line), base, columns, nullptr));
    assert(!std::strcmp(line, PREFIX "7.76,82,,,,,\r\n"));
}

} // namespace

int main()
{
    fileNames();
    telemetryHeaders();
    numbers();
    telemetryRows();
    invalidTelemetryChannels();
    weather();
    reuse();
    std::puts("log format passed");
}
