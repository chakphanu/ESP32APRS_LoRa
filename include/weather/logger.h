#pragma once

#include <stdint.h>
#include "sensors/snapshot.h"
#include "weather/binding.h"

namespace fw::wx {

enum class LogCell : uint8_t {
    Skip,    // No column: the field is disabled or its channel is out of range.
    Invalid, // Column with value 0, as the legacy logger wrote for a missing row.
    Value,   // Column with the selected value.
};

// Weather log view of one field. This deliberately keeps the LEGACY LOGGER
// RULE of logWeather, which differs from the APRS and JSON rule:
//
//   sample  if (binding.average && averagerate <= samplerate) || timeAvg == 0
//   average otherwise, including when binding.average is false
//
// timeAvg == 0 maps to !input.hasAverage(row). Bit r of shortAverageRows is
// set by the caller when sensor r's average interval <= its sample interval.
// Pure: no clock, settings or I/O.
LogCell logValue(const fw::sensor::Readings &input, Binding field, uint16_t shortAverageRows,
                 double &value);

} // namespace fw::wx
