#pragma once

#include <stdint.h>

#include "board/profile.h"

// The outputs of the AXP152 that go on and off with the power control. A board without this
// chip has none, and every call succeeds.
namespace fw::board {

#if FW_HAS_AXP152
// False: they are not on, and pwr_status says so.
bool enableSwitchedRails();
// Goes on at the rail nextRail. The caller sets it to 0 before each new restore.
bool restoreSwitchedRails(uint8_t &nextRail);
bool cutSwitchedRails();
#else
inline bool enableSwitchedRails() { return true; }
inline bool restoreSwitchedRails(uint8_t &) { return true; }
inline bool cutSwitchedRails() { return true; }
#endif

} // namespace fw::board
