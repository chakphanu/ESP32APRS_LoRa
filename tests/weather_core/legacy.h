#pragma once

// Reference copy of the pre-Phase-2b collect()/accumulate() path, used only to
// pin byte identity of the snapshot path (advance()/project()). Do not use in
// firmware. Copied verbatim from src/weather (commit fb00571) with private
// copies of its helpers, so later production changes cannot alter it.

#include <stddef.h>
#include <stdint.h>
#include "core.h"

namespace fw::wx::legacy {

// History as it was before the legacy fields were removed.
struct History {
    float gust[5]{};
    uint8_t nextGust = 0;
    int64_t intervalStart = 0; // Legacy accumulate() only.
    int midnightDay = -1;
    uint16_t head = 0;
    uint16_t count = 0;
    float total = 0;
    float lastRain = 0;

    // Owned by advance(). The legacy path keeps its midnight total in the
    // shared WeatherData instead.
    float midnightTotal = 0;
    uint32_t rainEpoch = 0;  // Observation::sourceEpoch of the rain baseline.
    uint8_t rainChannel = 0; // Zero until a rain row has been observed.
    uint32_t cycle = 0;      // Id of the last advanced cycle.
};

// All references are borrowed for the duration of collect().
struct Source {
    const Binding *fields;
    size_t fieldCount;
    const SensorData *rows;
    size_t rowCount;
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

} // namespace fw::wx::legacy
