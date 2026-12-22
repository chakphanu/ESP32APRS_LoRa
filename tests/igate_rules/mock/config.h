#pragma once

#include <cstdint>

#define RF_MODE_OFF 0
#define RF_MODE_LoRa 1
#define RF_MODE_G3RUH 2
#define RF_MODE_AIS 3
#define RF_MODE_GFSK 4

struct RadioConfig
{
    bool en = true;
    uint8_t mode = RF_MODE_LoRa;
};

struct Configuration
{
    RadioConfig rf;
    bool inet2rf = true;
    uint16_t inet2rfFilter = 0xffff;
    char igate_mycall[10] = "HS5TQA";
    uint8_t igate_ssid = 12;
};
extern Configuration config;
