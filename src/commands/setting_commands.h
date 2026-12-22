#pragma once

#include "at_parser.h"
#include "config.h"
#include <optional>

namespace fw::at {

// The commands that read or change one setting. Without a result it is another command.
// A password or key is told only if tellSecrets is true. Call it under an Edit.
std::optional<String> settingCommand(const Request &request, Configuration &config, bool tellSecrets);

} // namespace fw::at
