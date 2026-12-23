#pragma once

#include "../core/features.h"

// The settings of the second radio in a Configuration, null on a board with one, so that
// the code that uses them is left out there. A template takes const settings too, and
// needs no type of its own from the host tests.
template <class Settings> auto secondRadio(Settings &settings) -> decltype(&settings.rf)
{
    if constexpr (fw::feature::rf2)
        return &settings.rf1;
    else
        return nullptr;
}
