#pragma once

#include "sensors/data.h"

namespace fw::sensor {

enum class ReadingMode { Replace, Accumulate };

// The equation of a row: a * x * x + b * x + c.
double applyEquation(const float (&coefficients)[3], double raw);

// The adapter supplies one sample timestamp and the measurement before the equation.
void applyReading(SensorData &row, uint16_t sampleSeconds, uint16_t averageSeconds,
                  const float (&coefficients)[3], ReadingMode mode, double raw,
                  uint32_t nowMs);

bool isDue(const SensorData &row, uint32_t scanMs);

// Only the row that triggered the transaction receives the completion deadline.
void finishRead(SensorData &row, uint16_t sampleSeconds, bool success, uint32_t nowMs);

// Warm initialization invalidates visibility while retaining the current window.
void invalidateRows(SensorData (&rows)[SENSOR_NUMBER]);

// Full initialization preserves measurements. An identity change clears them
// unless the rain calibration changed within the same source and unit.
void resetRow(SensorData &row, bool preserveMeasurement, uint32_t nowMs);
void resetChangedRows(SensorData (&rows)[SENSOR_NUMBER], uint16_t identityMask,
                      uint16_t preserveRainMask, uint32_t nowMs);

} // namespace fw::sensor
