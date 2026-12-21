#pragma once

#include "board/pmu_profile.h"

#if FW_BOARD_HAS_AXP2101
#include <XPowersLib.h>
extern XPowersAXP2101 PMU;
#endif

#ifdef NAWS4
#include <XPowersLib.h>
extern XPowersAXP152 PMU;
#endif
