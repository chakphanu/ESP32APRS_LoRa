#pragma once

#include <stdint.h>

// Classify the APRS information field using the firmware FILTER_* flags.
// Keep the non-throwing contract visible to callers in other translation units.
uint16_t pkgType(const char *raw) noexcept;
