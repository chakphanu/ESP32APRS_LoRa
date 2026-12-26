#pragma once

#include "encoding.h"

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace fw::aprs {

struct PositionTelemetryChannels
{
    struct Channel
    {
        uint8_t slot;
        uint8_t sensorId;
    };
    Channel entries[telemetryBase91Channels];
    uint8_t count;
};

struct TelemetryAddress
{
    std::string_view source;
    uint8_t ssid;
    uint8_t pathIndex;
    // Resolved path text for indices 5 and above.
    std::string_view path;
    // As in the position report, a named station sends an Object with a
    // timestamp and an Item without one.
    std::string_view name;
    bool timestamp = false;
};

// The views are borrowed only for the duration of each call.
// Capacity includes the NUL. A zero result means failure and clears out[0]
// when the caller provides space. Metadata headers include the addressee.
size_t formatTelemetryHeader(const TelemetryAddress &address, bool metadata, char *out, size_t cap);

// Fields are five analog channels followed by eight digital channels.
size_t formatTelemetryLabels(const TelemetryAddress &address, bool units,
                             const std::string_view (&fields)[13], char *out, size_t cap);
// Without a channel selection, use all five coefficient rows in configured order.
// Otherwise, pack the selected rows and pad the remaining rows with 0,1,0.
size_t formatTelemetryEqns(const TelemetryAddress &address, const float (&coefficients)[5][3],
                           char *out, size_t cap, const PositionTelemetryChannels *channels = nullptr);
size_t formatTelemetryBits(const TelemetryAddress &address, uint8_t active, std::string_view comment,
                           char *out, size_t cap);
size_t formatTelemetryData(const TelemetryAddress &address, unsigned sequence,
                           const uint8_t (&values)[5], uint8_t bits, uint8_t active,
                           char *out, size_t cap);

} // namespace fw::aprs
