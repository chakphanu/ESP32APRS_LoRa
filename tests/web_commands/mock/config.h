#pragma once
#include "command_mode.h"
struct Configuration
{
    char http_username[8] = "admin", http_password[8] = "pw";
    fw::CommandMode message_commands = fw::CommandMode::Off;
};
extern Configuration config;
