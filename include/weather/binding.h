#pragma once

#include <stdint.h>

namespace fw::wx {

// Zero disables a field. Other channels are one-based, as in saved settings.
struct Binding {
    uint8_t channel;
    bool average;
};

} // namespace fw::wx
