#pragma once

namespace fw::board {

// The voltage is the last value from either writer. Only maintenance
// controls whether Web displays it, even when a sensor overwrites it.
struct BatterySnapshot {
    float voltage;
    bool maintenanceValid;
};

BatterySnapshot batterySnapshot();
// In V, for the display and the web. The equation of the sensor row does not apply to it.
void publishSensorVoltage(float voltage);

// Thermistor readings have their own sampling times.
float ntcTemperature();
// For the fan and the beacon. The equation of the sensor row does not apply to it.
void publishNtcTemperature(float celsius);

} // namespace fw::board
