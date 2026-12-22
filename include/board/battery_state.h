#pragma once

namespace fw::board {

// The last voltage that the board has measured, in V. A sensor row never writes it, since
// the cut-off of a BUOY reads it. Not valid while the newest try has failed.
struct BatterySnapshot {
    float voltage;
    bool maintenanceValid;
};

BatterySnapshot batterySnapshot();

// Thermistor readings have their own sampling times.
float ntcTemperature();
// For the fan and the beacon. The equation of the sensor row does not apply to it.
void publishNtcTemperature(float celsius);

} // namespace fw::board
