#pragma once

#ifdef LOG_FILE
#include "config.h"
#include "storage/weather_log.h"
#include <cstddef>
#include <ctime>

namespace fw::storage {

// Column plan of one telemetry log, captured under the settings guard.
struct TelemetryColumns {
    uint8_t channels[5];
    bool averages[5];
    char parameters[5][10];
    char units[5][10]; // Of the sensor rows, like the cells.
    uint16_t thousandths; // Bit set for a sensor row with three digits after the point.
    float timeZone;
};

// The leading columns of every row. The position decides whether the motion
// is known.
struct RowBase {
    const struct tm &time;
    const fw::position::PositionData &position;
    double speed;
    double course;
};

// Enough for every header with full-width settings, and for any row whose
// numbers have a sane size. Both include the CR LF and the terminator.
constexpr size_t logHeaderCapacity = 640;
constexpr size_t logRowCapacity = 512;

// Text of the monthly CSV logs. These functions use no clock, settings, lock
// or file. A header or row is one complete line with its CR LF. Each function
// returns the length without the terminator. Text that does not fit gives 0
// and an empty string, never a partial line.
size_t formatFileName(char *out, size_t capacity, const char *prefix, const struct tm &time);
size_t formatTelemetryHeader(char *out, size_t capacity, const TelemetryColumns &columns);
size_t formatWeatherHeader(char *out, size_t capacity, const WeatherLog &report);
// readings is null while no sensor snapshot is available.
size_t formatTelemetryRow(char *out, size_t capacity, const RowBase &base,
                          const TelemetryColumns &columns, const fw::sensor::Readings *readings);
size_t formatWeatherRow(char *out, size_t capacity, const RowBase &base, const WeatherLog &report);

} // namespace fw::storage
#endif // LOG_FILE
