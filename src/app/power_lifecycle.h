#pragma once

#include "board/profile.h"

void updatePowerActivity();

// Run as the final operation in each application loop iteration.
void servicePowerLifecycle();

#if !FW_IS_BUOY
// Loop-owned manual shutdown. Return false if admission or a rail operation fails.
bool shutdownFromButton();
#endif
