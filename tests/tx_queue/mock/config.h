#pragma once

#include <stdint.h>

#define RF_MODE_AIS 3

struct Configuration
{
    bool igate_en = true, rf_en = true, rf1_en = true, trk_en = false;
    uint8_t rf_mode = 1, rf1_mode = 1;
    uint16_t aprs_port = 14580, tx_timeslot = 2000;
};
extern Configuration config;
