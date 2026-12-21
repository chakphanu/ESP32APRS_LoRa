#pragma once

#include <stddef.h>
#include <stdint.h>
#include "weather/data.h"
#include "sensors/data.h"

namespace fw::wx {

enum class Report { Aprs, JsonSample, JsonAverage };

// Zero disables a field. Other channels are one-based, as in the saved config.
struct Binding {
    uint8_t channel;
    bool average;
};

// All references are borrowed for the duration of collect().
struct Source {
    const Binding *fields;
    size_t fieldCount;
    const SensorData *rows;
    size_t rowCount;
};

struct RainEntry {
    uint32_t timestamp;
    float amount;
};

constexpr size_t rainCapacity = 1440;
struct History {
    float gust[5]{};
    uint8_t nextGust = 0;
    int64_t intervalStart = 0;
    int midnightDay = -1;
    uint16_t head = 0;
    uint16_t count = 0;
    float total = 0;
    float lastRain = 0;
};

struct RainInput {
    int64_t seconds;
    int utcDay;  // Negative if the calendar conversion failed.
    uint32_t interval;
    RainEntry *entries; // Caller owns rainCapacity entries, or null if unavailable.
};

inline bool readValue(const SensorData *rows, size_t count, Binding field, double &value)
{
    if (!rows || field.channel == 0 || field.channel > count)
        return false;

    const SensorData &row = rows[field.channel - 1];
    if (!row.visable)
        return false;
    value = field.average && row.timeAvg > 0 ? row.average : row.sample;
    return true;
}

void accumulate(WeatherData &data, History &history, float rain, const RainInput &input);
void collect(WeatherData &data, History &history, const Source &source, Report report,
             const RainInput &rain);

} // namespace fw::wx
