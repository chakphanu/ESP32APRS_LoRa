#pragma once

#include <cstddef>
#include <cstdint>

// The last lines of the log. Every task writes them with log_printf(), the sender of
// syslog and the page Logging read them, each with a cursor of its own. Built only with
// the feature syslog, so every call stands under fw::feature::syslog.
namespace fw::logging {

inline constexpr uint8_t errorSeverity = 3, warningSeverity = 4, infoSeverity = 6, debugSeverity = 7;

struct Line
{
    uint32_t number = 0; // From 1 since the start of the device.
    uint32_t atMs = 0;
    uint16_t length = 0;
    uint16_t times = 0; // How often this line came: 1, more for a repeated error, warning or info.
    uint8_t severity = 0;
    char text[224] = {};
};

// Of a line of the log macros, or of their format: "[  12][E][file:1] fn(): text".
// 0 without a level.
uint8_t severityOf(const char *line);

// A copy of the first line after the number `after`. False: none is ready yet. The
// numbers that are left out are lines that were dropped or have made room.
bool next(uint32_t after, Line &out);
// The number of the newest line, 0 before the first.
uint32_t newest();
// Ends the start phase, in which a full buffer keeps the first lines.
void endStart();

} // namespace fw::logging
