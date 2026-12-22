#pragma once

struct Configuration
{
    const char *http_username;
    const char *http_password;
};
extern Configuration config;
bool switchOffSignedCommands(const char *filename, bool &wasOn);
