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
    bool msg_enable = true, digi_en = false, trk_en = false, wx_en = false, tlm0_en = false;
    char msg_mycall[10] = "HS5TQA-9";
    char digi_mycall[10] = "HS5TQA", trk_mycall[10] = "HS5TQA", wx_mycall[10] = "HS5TQA", tlm0_mycall[10] = "HS5TQA";
    uint8_t digi_ssid = 3, trk_ssid = 7, wx_ssid = 13, tlm0_ssid = 0;
};
extern Configuration config;
