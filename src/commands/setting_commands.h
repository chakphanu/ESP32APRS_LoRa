#pragma once

#include "at_parser.h"
#include "config.h"
#include "at_command.h"
#include <optional>

namespace fw::at {

// The commands that read or change one setting. Without a result it is another command.
// Hold an Edit for a set and a Read or Edit for a query. Rejected values leave settings unchanged.
std::optional<String> settingCommand(const Request &request, Configuration &config, AtSource source);

// "BW" for the key "bandwidth" of settings::radioGroup. The key itself if no command has it.
const char *radioSettingName(const char *key);

} // namespace fw::at
