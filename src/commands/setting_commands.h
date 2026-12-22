#pragma once

#include "at_parser.h"
#include "config.h"
#include "handleATCommand.h"
#include <optional>

namespace fw::at {

// The commands that read or change one setting. Without a result it is another command.
// A value that the web pages would refuse gives ERR and changes nothing. Call it under an Edit.
std::optional<String> settingCommand(const Request &request, Configuration &config, AtSource source);

} // namespace fw::at
