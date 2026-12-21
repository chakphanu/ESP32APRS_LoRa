#pragma once

#include <Arduino.h>
#include "board/analog_pins.h"

namespace fw::board {

// Reproduce the early GPIO claims before the I2C board admission checks.
// The real pin admission and failure paths are tested in adc_owner.
inline bool prepareAnalogPins()
{
#ifdef APRS_LORA_HT
    pinMode(batteryAdcPin, ANALOG);
#elif defined(HELTEC_HTIT_TRACKER) || defined(HELTEC_V3_GPS)
    pinMode(batteryGatePin, INPUT_PULLUP);
    digitalWrite(batteryGatePin, HIGH);
#endif
    return true;
}

} // namespace fw::board
