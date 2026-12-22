#pragma once
#include "Arduino.h"
struct Radio { bool en = true; };
struct Configuration
{
    bool at_cmd_msg = false;
    char msg_mycall[10] = "N0CALL-10";
    char http_password[64] = "admin";
    Radio rf, rf1;
    int wifi_power = 0;
    int frequency = 0; // What the commands of the test change.
};
extern Configuration config;
