#pragma once

#include <stdint.h>

namespace fw::board
{
using PulseHandler = void (*)(void *);

// Setup only. Capture the boot pin exclusions before starting the worker.
void initializeDigitalInputs();

// Serialized by the sensor worker. A failed operation may require release
// retry. After initialization, releasing an unused or invalid pin succeeds.
// Pulse and logic may share a pin.
bool attachPulseInput(uint16_t pin, PulseHandler handler);
bool releasePulseInput(uint16_t pin);
bool pulseInputReady(uint16_t pin);

bool claimLogicInput(uint16_t pin);
bool releaseLogicInput(uint16_t pin);
bool readLogicInput(uint16_t pin, bool &high);
}
