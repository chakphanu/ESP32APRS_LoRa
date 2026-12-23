#pragma once

#include "board/profile.h"

// What the PMU has to say to the power modes. A board without one refuses nothing.
namespace fw::board {

enum class PmuCheck { Allowed, Unavailable, Charging };

#if FW_HAS_AXP152 || FW_HAS_AXP2101
// Before a change of the mode. Charging is only reported when it is asked for.
PmuCheck checkPmu(bool checkCharging);
#else
inline PmuCheck checkPmu(bool) { return PmuCheck::Allowed; }
#endif

#if FW_HAS_AXP2101
// Before a sleep: the pin of the PMU may end it.
void armPmuWake();
#else
inline void armPmuWake() {}
#endif

} // namespace fw::board
