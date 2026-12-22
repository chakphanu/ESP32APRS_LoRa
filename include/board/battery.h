#pragma once

#include "board/profile.h"

void serviceBattery();
#if FW_IS_BUOY
void serviceBuoyHeartbeat();
#else
inline void serviceBuoyHeartbeat() {}
#endif
