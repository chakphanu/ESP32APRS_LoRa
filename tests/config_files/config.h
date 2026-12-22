#pragma once

struct Configuration
{
    const char *http_username;
    const char *http_password;
};
extern Configuration config;
bool switchOffMessageCommands(const char *filename, bool &wasOn);
