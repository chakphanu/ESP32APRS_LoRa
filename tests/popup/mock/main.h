#pragma once
#include <Arduino.h>
#include "display/queue.h"
#include "display/runtime.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"

#define TXCH_TCP 0
#define TXCH_RF 1
#define TXCH_DIGI 2
#define TXCH_3PTY 3

struct Configuration
{
    bool rx_display = true, tx_display = true, h_up = false;
    int dispDelay = 3, disp_brightness = 100;
    unsigned dispFilter = 0, filterDistant = 0;
};
extern Configuration config;
extern int16_t SB_HEADING;
inline void ledcWrite(int, int) {}
