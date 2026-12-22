#pragma once

#include <stdint.h>

#define RF_MODE_AIS 3

struct RadioConfig
{
    bool en = true;
    uint8_t mode = 1;
};

struct Configuration
{
    RadioConfig rf, rf1;
    bool igate_en = true, trk_en = false;
    uint16_t aprs_port = 14580, tx_timeslot = 2000;
};
extern Configuration config;
