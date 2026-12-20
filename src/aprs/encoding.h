#pragma once

#include <cstddef>
#include <cstdint>

namespace fw::aprs {

constexpr uint16_t telemetryBase91Max = 8280;
constexpr size_t telemetryBase91Channels = 5;
constexpr size_t telemetryBase91Capacity = 2 + 2 * (1 + telemetryBase91Channels) + 1;

// Capacity includes the NUL. Failure returns zero and clears output[0] if possible.
size_t encodeTelemetryBase91(uint16_t sequence, const uint16_t *values, size_t count,
                            char *output, size_t capacity);

} // namespace fw::aprs
