#pragma once

#include <stddef.h>
#include <stdint.h>

namespace fw::wx {

// Zero disables a field. Other channels are one-based, as in saved settings.
struct Binding {
    uint8_t channel;
    bool average;
};

// One binding per WX flag, in flag order (index i maps to 1 << i).
constexpr size_t fieldCount = 26;

// Field routing captured once per cycle from the settings owner.
struct Plan {
    Binding fields[fieldCount]{};
};

} // namespace fw::wx
