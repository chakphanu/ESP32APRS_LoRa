#pragma once

namespace fw::board {

enum class TemperatureUse { Monitor, Telemetry };

// Call once during setup, before starting tasks. The sensor is installed
// on the first successful read and retained until the next boot.
bool initializeTsens();

// A failed, unavailable or busy sensor leaves celsius unchanged.
// On classic ESP32 only, Telemetry preserves the legacy ROM reading.
bool readChipTemperature(float &celsius, TemperatureUse use = TemperatureUse::Monitor);

} // namespace fw::board
