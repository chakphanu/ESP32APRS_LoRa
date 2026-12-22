#pragma once

#include <TimeLib.h>

namespace fw::gnss {

// Sets the clock of the device if it is more than two seconds away from the receiver. A
// receiver gives UTC, as the clock has it; only what people see is in their time zone.
// True if the clock was set.
bool syncClock(const tmElements_t &utc);

} // namespace fw::gnss
