#pragma once

#include <stdint.h>

namespace fw::board
{
// Early boot only: prepare the dedicated analog GPIOs, when present.
bool prepareAnalogPins();

// Setup only: capture approved board reservations and initialize the owner.
bool initializeAdc();

// Task context. All failures preserve the caller's output value.
bool readAdcMillivolts(uint16_t pin, uint32_t &out);

enum class BatteryUse : uint8_t { Maintenance, Sensor };
bool readBatteryMillivolts(BatteryUse use, uint32_t &out);

// Publish a pin-mux invalidation immediately after waking from light sleep.
// This is notification only; the next owner lease consumes it.
void invalidateAdcAfterSleep();

// Revalidate fixed pins and restore the dedicated gate when present.
bool resumeAnalogPins();

// Update dynamic pin restrictions and release unused non-fixed ADC bindings.
// False means busy: retry before admitting work under the new snapshot.
// Binding cleanup is best effort. Verify ownership before claiming another role.
bool setAdcInputs(uint64_t requested, uint64_t reserved);

// Worker snapshot boundary only, before configuring a digital sensor input.
// Reject fixed analog pins and existing ADC bindings.
bool availableForDigitalInput(uint16_t pin);
}
