#pragma once

#include "network/mqtt.h"

#ifdef MQTT
void mqtt_reconnect();
void mqtt_callback(char *topic, byte *payload, unsigned int length);
#endif
