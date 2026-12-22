// PINS lists the pins that the memory of this chip needs, MAYBE the ones that it needs in
// some chips of the same build.
#include "settings/pins.h"
#include <initializer_list>

using namespace fw::settings;

constexpr uint64_t maskOf(std::initializer_list<int> pins)
{
    uint64_t mask = 0;
    for (int pin : pins)
        if (pin >= 0)
            mask |= uint64_t{1} << pin;
    return mask;
}

static_assert(usablePins == (pinRange(0, lastPin) & ~maskOf({PINS})));
static_assert(maybeMemoryPins == maskOf({MAYBE}));

int main()
{
    for (const uint64_t found : {uint64_t{0}, maybeMemoryPins})
    {
        foundMemoryPins = found;
        for (int pin = -2; pin <= lastPin + 2; ++pin)
        {
            const bool inside = pin >= 0 && pin <= lastPin;
            if (usablePin(pin) != (inside && !((maskOf({PINS}) | found) >> pin & 1)))
                return 1;
        }
    }
    return 0;
}
