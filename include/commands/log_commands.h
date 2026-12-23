#pragma once

#include <Arduino.h>
#include <optional>

namespace fw::at {

#ifdef LOG_FILE
// AT+LOGSTAT? and AT+LOGREAD=<trk|igate|digi|wx>,<rows> on the RAM log.
// Needs no settings lock. Other commands give no value.
//
// AT+LOGREAD replies with at most replyLimit bytes of whole lines, first
// ROWS:<sent>/<found>. It leaves out the oldest rows that do not fit. If not
// even the newest row fits below its header, the headers are left out and the
// first line ends in ",NOHEADER". ERR if the limit is too small for that line.
std::optional<String> logCommand(const String &cmd, size_t replyLimit);
#else
inline std::optional<String> logCommand(const String &, size_t) { return std::nullopt; }
#endif

} // namespace fw::at
