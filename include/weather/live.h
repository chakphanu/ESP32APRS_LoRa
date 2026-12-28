#pragma once

#include <stdint.h>
#include "weather/binding.h"

namespace fw::wx {

// The weather as an APRS report would carry it now, for readers outside
// taskAPRS. The units are those of WeatherData. Bit i belongs to field i.
struct Live {
    uint32_t bound; // The field has a sensor.
    uint32_t valid; // Its value is known now.
    uint32_t old;   // It is valid, but its sensor should have given a newer one.
    float values[fieldCount];
    uint8_t row[fieldCount]; // The sensor row of a bound field, from 1; else 0.
};

// Copy the bindings and the latest readings. The gust is the peak of the last
// five reports and is not known before the first one. Any task, with no settings
// guard held. False when the settings are being edited.
bool captureLive(Live &out);

} // namespace fw::wx
