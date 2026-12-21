#pragma once

#include "devices.h"

namespace fw::sensor {

bool readBattery(const Reading &reading);
bool readCpuTemperature(const Reading &reading);
bool readGnss(const Reading &reading);
bool readLogic(const Reading &reading);
bool readPulse(const Reading &reading, uint8_t port);
InitOutcome initializePulse(const SensorInfo &sensor);

#if defined(T_BEAM_S3_1W)
void fanInit();
#endif

} // namespace fw::sensor
