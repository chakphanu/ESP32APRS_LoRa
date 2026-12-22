#pragma once
#include <Arduino.h>
#include "display/queue.h"
#include "display/runtime.h"
#include "command_mode.h"

struct Configuration {
    bool oled_enable = true;
    bool pwr_en = false;
    bool disp_flip = false;
    uint8_t disp_brightness = 100;
    int oled_timeout = 60;
    int dispDelay = 3;
    fw::CommandMode message_commands = fw::CommandMode::Off;
};
extern Configuration config;
extern const uint8_t LOGO[];
