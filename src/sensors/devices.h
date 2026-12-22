#pragma once

#include "core.h"
#include "inputs.h"
#include "measured.h"

namespace fw::sensor {

// A synchronous measurement uses one immutable settings snapshot and ticket.
// Only the worker can issue or finish the request. Drivers may submit a
// value or a failed result for each recipient, but cannot select another
// request or finish the transaction.
class Reading {
public:
    Reading(const SensorInputs &inputs, SensorCore &core, const Ticket &ticket)
        : inputs(inputs), core_(core), ticket_(ticket) {}
    Reading(const Reading &) = delete;
    Reading &operator=(const Reading &) = delete;

    const SensorInputs &inputs;
    int trigger() const { return ticket_.trigger; }
    bool accepts(int row) const
    {
        return row >= 0 && row < SENSOR_NUMBER &&
               (ticket_.targets & (uint16_t{1} << row)) != 0;
    }
    bool canSample(int row) const { return core_.canApply(ticket_, row); }
    // A value from a source that knows its unit. The equation of the row is a calibration.
    // A row of a type with another unit fails.
    bool publish(int row, Measured value) const;
    // A number from an input that measures anything. The equation of the row is the scale
    // to the unit of its type.
    // Both refuse a value that is not finite, before or after the equation, as a failed read.
    bool publishRaw(int row, double raw, ReadingMode mode = ReadingMode::Replace) const;
    bool fail(int row) const;
    // The source has no current value: withdraw the row instead of keeping it.
    bool invalidate(int row) const;

private:
    bool apply(int row, double raw, ReadingMode mode, bool atLimit) const;

    SensorCore &core_;
    const Ticket &ticket_;
};

// The adapter maps physical channels to logical row indices before each read.
uint16_t measurementTargets(const SensorInputs &inputs, int trigger);
// Other triggers blocked by a failed request for the same physical source.
uint16_t sharedRetryTriggers(const SensorInputs &inputs, int trigger);
// Narrow ADC and AXP2101 recipients to due rows and remember them for
// this scan, even when a new deadline wraps. Other families retain fanout.
uint16_t measurementTargets(const SensorInputs &inputs, int trigger, const SensorCore &core,
                            uint32_t scanMs, uint16_t &coveredRows);
// Offset in an M701 or M702 response, or -1 for an unsupported measurement.
int modbusResponseRegister(uint8_t port, uint16_t type);
// Admit the new snapshot after the settings lock has been released.
bool syncAdcInputs(const SensorInputs &inputs);
// Release the selected GPIO before an ADC or pulse binding can acquire it.
bool releaseUnusedLogicInput(const SensorInputs &inputs);
// Reconcile device ownership only at a worker transaction boundary.
void syncI2cInputs(const SensorInputs &inputs);
// The physical bus can survive power loss to its peripherals.
void invalidateI2cDevices();
void setupFixedSensors();
void prepareModbus(const SensorInputs &inputs);
bool readModbusSensor(const Reading &reading);
InitOutcome initializeI2cSensor(const SensorInputs &inputs, int row);
bool readI2cSensor(const Reading &reading);
InitOutcome initializeDevice(const SensorInputs &inputs, int row);
bool readDevice(const Reading &reading);
void dumpSensorData(const SensorInputs &inputs);

} // namespace fw::sensor
