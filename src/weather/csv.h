#pragma once

#include "weather/data.h"

namespace fw::wx {

// Parse a NUL-terminated weather stream into the caller's existing state.
bool parseCsv(const char *stream, WeatherData &data);

} // namespace fw::wx
