#pragma once

void updatePowerActivity();

// Run as the final operation in each application loop iteration.
void servicePowerLifecycle();

#ifndef BUOY
// Loop-owned manual shutdown. Return false if admission or a rail operation fails.
bool shutdownFromButton();
#endif
