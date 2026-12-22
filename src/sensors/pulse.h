#pragma once

#include "inputs.h"

namespace fw::sensor {

// Each counter can aggregate several physical inputs. Row order, sample
// period and calibration do not change the underlying set of pins.
struct PulsePlan {
    uint64_t pins[2]{};
    uint16_t rows[2]{};
    uint16_t rainRows = 0;
};

PulsePlan planPulses(const SensorInputs &inputs);
uint16_t changedPulseRows(const PulsePlan &next);
bool releaseChangedPulses(const PulsePlan &next);
void bindPulseRows(const SensorInputs &inputs, uint16_t eligible);
// After a time in which the pulses were not counted or the worker did not run. The sum of
// the rain still gets all pulses, but a rate leaves out those from before.
void restartPulseTimes();
// A counter that has not run long enough for a rate. The row stays due until then.
bool tooEarlyForRate(const SensorInfo &sensor, uint32_t nowMs);
unsigned long pendingPulses(unsigned channel);

} // namespace fw::sensor
