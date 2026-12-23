#pragma once

#include "board/profile.h"

namespace fw::board {

// Call after the system clock has been set from a good source: a clock chip keeps the time
// without power. False: there is none, or the clock is not set, or the chip refused it.
#if FW_HAS_PCF85063
bool keepTime();
#else
inline bool keepTime() { return false; }
#endif

} // namespace fw::board
