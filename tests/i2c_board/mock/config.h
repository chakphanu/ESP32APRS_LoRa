#pragma once
#include <cstdint>

#ifdef TEST_FACTORY_CONFIG
#include "../../../include/config.h"
using BoardConfig = Configuration;
#else

#define MODE_B 1

struct RadioConfig {
    bool en = false;
    int8_t tx_gpio = -1, rx_gpio = -1, dio1_gpio = -1;
    int8_t reset_gpio = -1, dio0_gpio = -1, dio2_gpio = -1;
    int8_t nss_gpio = -1, sclk_gpio = -1, miso_gpio = -1, mosi_gpio = -1;
};

struct BoardConfig {
    bool pwr_en = false;
    uint8_t pwr_mode = 0;
    bool i2c_enable = true;
    int8_t i2c_sda_pin = 8;
    int8_t i2c_sck_pin = 9;
    uint32_t i2c_freq = 400000;
    bool i2c1_enable = false;
    int8_t i2c1_sda_pin = -1;
    int8_t i2c1_sck_pin = -1;
    uint32_t i2c1_freq = 100000;
    bool oled_enable = true;
    int8_t pwr_gpio = -1;
    RadioConfig rf;
#ifdef RF2
    RadioConfig rf1;
#endif
};

extern BoardConfig config;

#endif
