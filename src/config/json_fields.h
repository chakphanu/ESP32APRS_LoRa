#pragma once

#include "command_mode.h"
#include <ArduinoJson.h>

struct Config_Struct;

// The settings as the JSON of the settings file, without the file.
namespace fw::settings {

void toJson(const Config_Struct &config, JsonDocument &doc);
// Fills in all settings of the file, also for keys that it lacks. True if an older
// version has written it in another way, so that it should be saved once.
bool fromJson(const JsonDocument &doc, Config_Struct &config);

// Which commands of messages the file allows.
CommandMode commandModeOf(const JsonDocument &doc);
void switchOffCommands(JsonDocument &doc);

} // namespace fw::settings
