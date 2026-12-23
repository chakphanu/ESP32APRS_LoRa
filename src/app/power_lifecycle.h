#pragma once

#include "board/profile.h"

void updatePowerActivity();

// Run as the final operation in each application loop iteration.
void servicePowerLifecycle();

// Loop-owned manual shutdown. Return false if admission or a rail operation fails.
bool shutdownFromButton();
