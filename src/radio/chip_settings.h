#pragma once

#include "config.h"
#include <radio_settings.h>

namespace fw::radio {

// The stored settings of radio 1 and 2.
inline constexpr RadioConfig Configuration::*storedRadio[] = {&Configuration::rf, &Configuration::rf1};

// What the library takes of them for radio 1 or 2. Both radios share the bus pins of RF1.
RadioSettings chipSettings(const Configuration &c, uint8_t channel);

} // namespace fw::radio
