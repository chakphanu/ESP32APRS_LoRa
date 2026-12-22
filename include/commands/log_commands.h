#pragma once

#include <Arduino.h>
#include <optional>

namespace fw::at {

// AT+LOGSTAT? and AT+LOGREAD=<trk|igate|digi|wx>,<rows> on the RAM log.
// Needs no settings lock. Other commands give no value.
std::optional<String> logCommand(const String &cmd);

// AT+LOGREAD replies with many lines, which one APRS message cannot carry.
bool isLogRead(const String &cmd);

} // namespace fw::at
