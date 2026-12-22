#pragma once

// Only a board with a fan has these.
#include <stdint.h>

namespace fw::sensor {

struct FanSnapshot {
    float temperature;
    uint8_t duty; // Last successfully applied percent (0..100).
    bool ready;   // Latest valid NTC and verified PWM since init or stop.
};

FanSnapshot fanSnapshot();
void fanInit();

} // namespace fw::sensor

// Control belongs to the sensor worker; the loop may stop a parked worker.
void fanTask();
void fanStop();
float getFanTemperature();
uint8_t getFanDuty();
