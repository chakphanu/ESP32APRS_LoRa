#pragma once

#include <esp32-hal-i2c.h>
#include <string>

namespace sensor_test {

enum class AdsStep {
    None, PreflightPointer, PreflightRead, Config, HighThreshold, LowThreshold, StatusPointer, StatusRead,
    ResultPointer, ResultRead
};

enum class AdsFault { None, Nack, Timeout, ShortRead };

struct AdsControls {
    bool present = true;
    uint8_t address = 0x48;
    int16_t samples[4]{16000, 16000, 16000, 16000};
    uint32_t readyAfterMs = 0;
    bool stuck = false;
    AdsStep failAt = AdsStep::None;
    AdsFault fault = AdsFault::None;
};

inline AdsControls adsMock[2];

esp_err_t adsWrite(uint8_t bus, uint16_t address, const uint8_t *data,
                   size_t length, uint32_t timeout);
esp_err_t adsRead(uint8_t bus, uint16_t address, uint8_t *data, size_t length,
                  uint32_t timeout, size_t *received);
bool testAds(const std::string &test);

} // namespace sensor_test
