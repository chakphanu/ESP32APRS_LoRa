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

} // namespace fw::aprs
