#pragma once

#include <cstdint>

namespace fw::board {

// The last voltage in V that measureBattery() has got, for the battery service or for a
// sensor row. Not valid while the newest try of the service has failed.
struct BatterySnapshot {
    float voltage;
    bool maintenanceValid;
    int8_t percent = -1; // Of the gauge of a PMU, with the voltage. -1: not known
};

BatterySnapshot batterySnapshot();

// Thermistor readings have their own sampling times.
float ntcTemperature();
// For the fan and the beacon. The equation of the sensor row does not apply to it.
void publishNtcTemperature(float celsius);

} // namespace fw::board
