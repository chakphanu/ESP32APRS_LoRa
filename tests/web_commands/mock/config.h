#pragma once
struct Configuration
{
    char http_username[8] = "admin", http_password[8] = "pw";
    bool at_cmd_msg = false;
};
extern Configuration config;
