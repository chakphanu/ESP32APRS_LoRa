#pragma once

#include <stdint.h>

// Classify the APRS information field using the firmware FILTER_* flags.
uint16_t pkgType(const char *raw);
