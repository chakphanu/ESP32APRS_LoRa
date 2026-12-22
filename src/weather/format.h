#pragma once

#include <stddef.h>
#include <stdint.h>
#include "weather/data.h"

namespace fw::wx {

// On success return the byte count excluding NUL. On failure return zero
// and leave the output empty if it has space for the terminator.
size_t formatAprs(const WeatherData &data, float altitude, char *out, size_t capacity);
size_t formatJson(const WeatherData &data, float altitude, int64_t seconds, char *out, size_t capacity);

} // namespace fw::wx
