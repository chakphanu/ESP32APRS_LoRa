#pragma once
#include <cstdint>
struct Configuration
{
    bool en_syslog = false;
    uint8_t syslog_level = 3;
    uint16_t syslog_port = 514;
    char syslog_server[64] = "";
    char host_name[32] = "test station";
};
extern Configuration config;
