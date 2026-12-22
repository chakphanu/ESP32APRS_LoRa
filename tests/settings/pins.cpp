// PINS lists the pins that the memory of this chip needs.
#include "settings/pins.h"
#include <initializer_list>

using namespace fw::settings;

constexpr bool needed(int pin)
{
    for (int other : {PINS})
        if (other == pin)
            return true;
    return false;
}

constexpr bool matches()
{
    for (int pin = 0; pin <= lastPin; ++pin)
        if (usablePin(pin) == needed(pin))
            return false;
    return !usablePin(-1) && !usablePin(lastPin + 1);
}
static_assert(matches());
