#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace fw::aprs {

struct TelemetryAddress
{
    std::string_view source;
    uint8_t ssid;
    uint8_t pathIndex;
    // Resolved path text for indices 5 and above.
    std::string_view path;
    // Optional object or item name. Names longer than three bytes use the named addressee.
    std::string_view name;
};

// The views are borrowed only for the duration of each call.
// Capacity includes the NUL. A zero result means failure and clears out[0]
// when the caller provides space. Metadata headers include the addressee.
size_t formatTelemetryHeader(const TelemetryAddress &address, bool metadata, char *out, size_t cap);
size_t formatTelemetryFrame(const TelemetryAddress &address, bool metadata, std::string_view body,
                            char *out, size_t cap);

// Fixed TLM0 channel order: five analog channels followed by eight digital channels.
size_t formatTelemetryLabels(const TelemetryAddress &address, bool units,
                             const std::string_view (&fields)[13], char *out, size_t cap);
size_t formatTelemetryEqns(const TelemetryAddress &address, const float (&coefficients)[5][3],
                           char *out, size_t cap);
size_t formatTelemetryBits(const TelemetryAddress &address, uint8_t active, std::string_view comment,
                           char *out, size_t cap);
size_t formatTelemetryData(const TelemetryAddress &address, unsigned sequence,
                           const uint8_t (&values)[5], uint8_t bits, uint8_t active,
                           char *out, size_t cap);

} // namespace fw::aprs
