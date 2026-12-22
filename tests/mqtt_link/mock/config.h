#pragma once

#include <cstdint>

struct Configuration
{
    bool en_mqtt, at_cmd_mqtt;
    char mqtt_host[63], mqtt_topic[63], mqtt_subscribe[63], mqtt_user[32], mqtt_pass[63];
    uint16_t mqtt_port;
};
extern Configuration config;
