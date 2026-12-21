#pragma once
#include <cstdint>
#include "esp_idf_version.h"
#include "soc/soc_caps.h"

class TwoWire {
public:
    constexpr explicit TwoWire(uint8_t controller) : controller_(controller) {}
    bool begin(int sda, int scl, uint32_t clockHz);
    uint32_t getClock();
    uint16_t getTimeOut();
private:
    uint8_t controller_;
};
extern TwoWire Wire;
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 0)
#if SOC_I2C_NUM > 1
extern TwoWire Wire1;
#endif
#elif SOC_HP_I2C_NUM > 1
extern TwoWire Wire1;
#endif
