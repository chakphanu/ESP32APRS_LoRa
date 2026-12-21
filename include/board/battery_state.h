#pragma once

namespace fw::board {

// The voltage is the last value from either writer. Only maintenance
// controls whether Web displays it, even when a sensor overwrites it.
struct BatterySnapshot {
    float voltage;
    bool maintenanceValid;
};

BatterySnapshot batterySnapshot();
void publishSensorVoltage(float voltage);

// Thermistor readings have their own sampling times.
float ntcTemperature();
void publishNtcTemperature(float celsius);

} // namespace fw::board
