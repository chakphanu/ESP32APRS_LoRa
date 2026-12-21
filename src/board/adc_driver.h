#pragma once

#include <stdint.h>
#include "hal/adc_types.h"

namespace fw::board::adc
{
struct Channel
{
    adc_unit_t unit;
    adc_channel_t channel;
};

// Resolve a GPIO to a supported oneshot ADC channel without changing hardware.
bool resolve(uint16_t pin, Channel &out);

// The caller must hold the board ADC mutex and own the pin represented by
// channel (from resolve). Set configure on first use or after a pin mux change.
// Only skip configuration after a successful read with the current pin binding.
// Driver resources persist for the lifetime of the boot. Failure leaves output
// unchanged; negative calibration results fail and zero millivolts is valid.
bool readChannel(Channel channel, bool configure, uint32_t &millivolts);
}
