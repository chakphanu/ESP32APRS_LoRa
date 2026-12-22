#pragma once
#include "command_mode.h"
struct Configuration
{
    fw::CommandMode message_commands = fw::CommandMode::Off;
};
extern Configuration config;
