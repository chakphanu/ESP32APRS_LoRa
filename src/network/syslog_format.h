#pragma once

#include <cstddef>
#include <cstdint>

// RFC 5424 and the severities. No I/O.
namespace fw::syslog {

inline constexpr uint8_t errorSeverity = 3, warningSeverity = 4, infoSeverity = 6, debugSeverity = 7;

// Of a line of the log macros, or of their format: "[  12][E][file:1] fn(): text".
uint8_t severityOf(const char *line);
// The highest severity that a level of the settings lets pass: error, warning, info, debug.
uint8_t limitOf(uint8_t level);
// One message with the facility local0. unixMs below 0: the clock is not set. Returns the
// length, 0 for a text without content.
size_t formatMessage(char *out, size_t capacity, uint8_t severity, int64_t unixMs, const char *host, const char *text,
                     size_t length);

} // namespace fw::syslog
