#pragma once

#include <stddef.h>
#include <stdint.h>
#include "weather/binding.h"
#include "weather/data.h"
#include "sensors/data.h"
#include "sensors/snapshot.h"

namespace fw::wx {

enum class Report { Aprs, JsonSample, JsonAverage };

// One binding per WX flag, in flag order (index i maps to 1 << i).
constexpr size_t fieldCount = 26;
static_assert(WX_VSOLAR == (uint32_t{1} << (fieldCount - 1)), "Weather mapping size changed");

struct RainEntry {
    uint32_t timestamp;
    float amount;
};

constexpr size_t rainCapacity = 1440;

// Weather state that survives between scheduled cycles. Each instance is
// independent; the caller owns it and the rain ring passed with each cycle.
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

// Field routing captured once per cycle from the settings owner.
struct Plan {
    Binding fields[fieldCount]{};
};

// Time and storage of one scheduled report cycle.
struct Cycle {
    uint32_t id;        // Nonzero and different from the previous cycle.
    int64_t seconds;    // UTC seconds.
    int utcDay;         // Negative if the calendar conversion failed.
    RainEntry *entries; // Caller owns rainCapacity entries, or null if unavailable.
};

// What one cycle derived from the history. It is stamped with the snapshot
// it consumed so that a projection never combines it with another revision.
struct Summary {
    uint32_t cycle = 0; // Zero until the first advance.
    uint32_t revision = 0;
    uint32_t inputsVersion = 0;
    float gust = 0;         // Peak of the last five cycles.
    float rain = 0;         // Value of the r field: the rain row as read.
    float rain24hr = 0;
    float rainMidnight = 0;

    bool matches(const fw::sensor::SensorSnapshot &input) const
    {
        return cycle != 0 && revision == input.revision &&
               inputsVersion == input.value.inputsVersion;
    }
};

// Read one field from a published snapshot. A row must be valid. The average
// is used only when the binding asks for it and the row has one.
//
// hasAverage(row) replaces the legacy SensorData test timeAvg > 0. The
// producer sets the bit when an average is first computed (timeAvg changes)
// and clears it when the row identity is reset (timeAvg becomes zero), so the
// two agree except when millis() is exactly zero as the average is stored:
// timeAvg is then zero while the bit is set, and the average is now used.
bool readValue(const fw::sensor::Readings &input, Binding field, double &value);

// Advance gust and rain history exactly once for a scheduled cycle and write
// that cycle's summary. A repeated or zero cycle id changes nothing and
// returns false. Rendering and retransmission must not call this.
//
// Rain is the cumulative value of the bound row. A new rain source (another
// channel, or a changed Observation::sourceEpoch of the same row) rebases the
// baseline to its first valid value without counting the jump; the 24 h ring
// and the midnight total are kept. With an unchanged epoch the baseline is
// kept, so a calibration change that preserves the producer's accumulated
// value loses and duplicates nothing. The legacy interval reset is not
// applied: it zeroed the baseline and counted the whole cumulative value
// again at each boundary.
bool advance(History &history, Summary &summary, const Plan &plan,
             const fw::sensor::SensorSnapshot &input, const Cycle &cycle);

// Fill a report view without changing any state. The output is cleared first.
// APRS uses each binding's average flag, the gust peak and rain of the summary
// (omitted unless the summary matches the input revision), and clamps the
// projected humidity to 99. JSON forces sample or average for every field,
// reads gust directly and never reports rain.
void project(WeatherData &out, const Summary &summary, const Plan &plan,
             const fw::sensor::SensorSnapshot &input, Report report);

// ---------------------------------------------------------------------------
// Legacy entry points used by adapter.cpp until Phase 2b moves it to the
// snapshot API. Remove with that change; do not add new callers.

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

namespace detail {

// Shared by the legacy and snapshot paths in rain.cpp and fields.cpp.
// Expire entries a day old, keep capacity and append one cycle's delta.
void appendRain(History &history, RainEntry *entries, uint32_t now, float delta);
// Advance rain for one cycle. 'value' is the bound row's value if 'visible'.
void advanceRain(History &history, Summary &summary, uint8_t channel, bool visible,
                 float value, uint32_t epoch, const Cycle &cycle);

} // namespace detail

} // namespace fw::wx
