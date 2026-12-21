#pragma once
#include <cstdint>

#ifdef TEST_FACTORY_CONFIG
#include "../../../include/config.h"
using BoardConfig = Configuration;
#else

#define MODE_B 1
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
    bool rf_en = false;
    int8_t rf_tx_gpio = -1, rf_rx_gpio = -1, rf_dio1_gpio = -1;
    int8_t rf_reset_gpio = -1, rf_dio0_gpio = -1, rf_dio2_gpio = -1;
    int8_t rf_nss_gpio = -1, rf_sclk_gpio = -1, rf_miso_gpio = -1, rf_mosi_gpio = -1;
#ifdef RF2
    bool rf1_en = false;
    int8_t rf1_tx_gpio = -1, rf1_rx_gpio = -1, rf1_dio1_gpio = -1;
    int8_t rf1_reset_gpio = -1, rf1_dio0_gpio = -1, rf1_dio2_gpio = -1;
    int8_t rf1_nss_gpio = -1, rf1_sclk_gpio = -1, rf1_miso_gpio = -1, rf1_mosi_gpio = -1;
#endif
};

extern BoardConfig config;

#endif
