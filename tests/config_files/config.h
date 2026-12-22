#pragma once

struct Configuration
{
    const char *http_username;
    const char *http_password;
};
extern Configuration config;
enum class FileCheck { Good, NotSettings, Failed };
FileCheck switchOffMessageCommands(const char *filename, bool &wasOn);
