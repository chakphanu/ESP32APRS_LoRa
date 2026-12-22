#pragma once
#include "Arduino.h"
struct Configuration
{
    struct { bool en = true; float freq = 433.775F, bw = 125; uint8_t sf = 12, cr = 5; int8_t power = 10, pa = 0, max_power = 22; } rf;
};
extern Configuration config;
extern time_t systemUptime;
