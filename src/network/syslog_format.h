#pragma once

#include "app/log_lines.h"

#include <cstddef>
#include <cstdint>

// RFC 5424 and the levels of the settings. No I/O.
namespace fw::syslog {

// The highest severity that a level of the settings lets pass: error, warning, info, debug.
uint8_t limitOf(uint8_t level);
// One message with the facility local0. unixMs below 0: the clock is not set. Returns the
// length, 0 for a text without content.
size_t formatMessage(char *out, size_t capacity, uint8_t severity, int64_t unixMs, const char *host, const char *text,
                     size_t length);

} // namespace fw::syslog
