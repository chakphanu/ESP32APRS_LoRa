#pragma once

void serviceBattery();
#ifdef BUOY
void serviceBuoyHeartbeat();
#else
inline void serviceBuoyHeartbeat() {}
#endif
