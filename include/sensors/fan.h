#pragma once

#if defined(T_BEAM_S3_1W)
#include <stdint.h>

namespace fw::sensor {

struct FanSnapshot {
    float temperature;
    uint8_t duty; // Last successfully applied percent (0..100).
    bool ready;   // Valid NTC and verified PWM since the last init or stop.
};

FanSnapshot fanSnapshot();
void fanInit();

} // namespace fw::sensor

// Control belongs to the sensor worker; the loop may stop a parked worker.
void fanTask();
void fanStop();
float getFanTemperature();
uint8_t getFanDuty();
#endif
