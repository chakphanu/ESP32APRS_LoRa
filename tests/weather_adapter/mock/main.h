#pragma once

// Host stand-in for the firmware main.h with only what the WX report reads.
// The values are copied from include/main.h.
#include <Arduino.h>
#include "config.h"

#define LOG_WX (1 << 3)

#ifdef MQTT
#define MQTT_TOPIC_WX (1 << 1)
#endif
