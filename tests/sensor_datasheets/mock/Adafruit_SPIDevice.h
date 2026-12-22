#pragma once

#include <Arduino.h>

// The register library names it. No sensor of this test has SPI.
struct Adafruit_SPIDevice {
    bool write(const uint8_t *, size_t, const uint8_t * = nullptr, size_t = 0) { std::abort(); }
    bool write_then_read(const uint8_t *, size_t, uint8_t *, size_t, uint8_t = 0) { std::abort(); }
};
