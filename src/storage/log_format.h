#pragma once

#ifdef LOG_FILE
#include <Arduino.h>
#include "config.h"
#include "storage/weather_log.h"
#include <ctime>

namespace fw::storage {

// Column plan of one telemetry log, captured under the settings guard.
struct TelemetryColumns {
    uint8_t channels[5];
    bool averages[5];
    char parameters[5][10];
    char units[5][8];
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

// Text of the monthly CSV logs. These functions use no clock, settings, lock
// or file.
void formatFileName(char *name, const char *prefix, const struct tm &time);
String telemetryHeader(const TelemetryColumns &columns);
String weatherHeader(const WeatherLog &report);
// readings is null while no sensor snapshot is available.
void formatTelemetryRow(char *data, const RowBase &base, const TelemetryColumns &columns,
                        const fw::sensor::Readings *readings);
void formatWeatherRow(char *data, const RowBase &base, const WeatherLog &report);

} // namespace fw::storage
#endif // LOG_FILE
