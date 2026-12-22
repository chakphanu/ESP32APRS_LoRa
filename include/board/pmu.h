#pragma once

#include "board/profile.h"

#if FW_HAS_AXP2101
#include <XPowersLib.h>
extern XPowersAXP2101 PMU;
#endif

#if FW_HAS_AXP152
#include <XPowersLib.h>
extern XPowersAXP152 PMU;
#endif
