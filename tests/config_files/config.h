#pragma once
#include "command_mode.h"

struct Configuration
{
    const char *http_username;
    const char *http_password;
    fw::CommandMode message_commands = fw::CommandMode::Off;
    bool keep_absent_keys = false;
};
extern Configuration config;
enum class FileCheck { Good, NotSettings, Failed };
FileCheck switchOffMessageCommands(const char *filename, bool &wasOn);
