#pragma once

#include "at_parser.h"
#include <Arduino.h>
#include <optional>

namespace fw::at {

// AT+RF_STATUS? and AT+RF1_STATUS?: what the radio does with the stored settings, and which
// one it waits for. Without a result it is another command. Call it without an Edit, which
// would show every radio as changing.
std::optional<String> radioCommand(const Request &request);

} // namespace fw::at
