#pragma once

#include <Arduino.h>

// The register library names it. No sensor of this test uses it.
struct Adafruit_GenericDevice {
    bool writeRegister(uint8_t *, uint8_t, const uint8_t *, uint16_t) { std::abort(); }
    bool readRegister(uint8_t *, uint8_t, uint8_t *, uint16_t) { std::abort(); }
};
