#pragma once
#include <Arduino.h>
#include "display/queue.h"
#include "display/runtime.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"

struct Configuration
{
    bool rx_display = true, tx_display = true, h_up = false;
    int dispDelay = 3, disp_brightness = 100;
    unsigned dispFilter = 0, filterDistant = 0;
};
extern Configuration config;
extern int16_t SB_HEADING;
inline int backlight;
inline void ledcWrite(int, int level) { backlight = level; }
