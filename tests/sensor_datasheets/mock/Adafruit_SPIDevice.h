#pragma once

#include <Arduino.h>

// The register library names it. No sensor of this test has SPI.
struct SPIClass {};
inline SPIClass SPI;
enum { SPI_BITORDER_MSBFIRST, SPI_MODE0 };
struct Adafruit_SPIDevice {
    Adafruit_SPIDevice(...) { std::abort(); }
    bool begin() { std::abort(); }
    bool write(const uint8_t *, size_t, const uint8_t * = nullptr, size_t = 0) { std::abort(); }
    bool write_then_read(const uint8_t *, size_t, uint8_t *, size_t, uint8_t = 0) { std::abort(); }
};
