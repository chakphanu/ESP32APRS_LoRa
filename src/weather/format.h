#pragma once

#include <stddef.h>
#include <stdint.h>
#include "weather/data.h"

namespace fw::wx {

// Preserve the target wire representation until a separate protocol change.
enum class NegativeTemperature : uint8_t { WrapAsUnsigned, ClampToZero };

// On success return the byte count excluding NUL. On failure return zero
// and leave the output empty if it has space for the terminator.
size_t formatAprs(const WeatherData &data, float altitude, char *out, size_t capacity,
                  NegativeTemperature negative = NegativeTemperature::WrapAsUnsigned);
size_t formatJson(const WeatherData &data, float altitude, int64_t seconds, char *out, size_t capacity);

} // namespace fw::wx
