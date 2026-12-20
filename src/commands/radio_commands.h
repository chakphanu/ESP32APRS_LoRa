#pragma once

#include "at_parser.h"
#include "config.h"
#include <optional>

namespace fw::at {

// An unhandled command continues to the other domains, including RF GPIO.
std::optional<String> radioCommand(const Request &request, Configuration &settings);

} // namespace fw::at
