#pragma once
#include "Arduino.h"
#include "command_mode.h"
struct RadioConfig { bool en; int freq; };
struct Configuration
{
    fw::CommandMode message_commands = fw::CommandMode::Off;
    char msg_mycall[10] = "N0CALL-10";
    char http_password[64] = "admin";
    RadioConfig rf{true, 0}, rf1{true, 0}; // The commands of the test change the frequency.
    int wifi_power = 0;
};
extern Configuration config;
