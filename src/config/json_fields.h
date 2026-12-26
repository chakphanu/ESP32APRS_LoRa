#pragma once

#include "command_mode.h"
#include <ArduinoJson.h>

struct Config_Struct;

// The settings as the JSON of the settings file, without the file.
namespace fw::settings {

void toJson(const Config_Struct &config, JsonDocument &doc);
// Fills in all settings of the file, also for keys that it lacks. True if an older
// version has written it in another way, or a power was too high for the board, so that it
// should be saved once. loweredDrives gets a bit for each such radio.
bool fromJson(const JsonDocument &doc, Config_Struct &config, uint8_t *loweredDrives = nullptr);

// Marks in a filter of deserializeJson() the keys that toJson() does not write, because
// this build lacks their feature or controller. False if there are none.
bool markAbsentKeys(JsonDocument &filter);

// Whether this is a settings file at all, and not some other JSON.
inline constexpr const char *settingsFileKeys[] = {"WiFiMode", "rfMode", "igateMycall"};
bool isSettingsFile(const JsonDocument &doc);

// Which commands of messages the file allows.
CommandMode commandModeOf(const JsonDocument &doc);
void switchOffCommands(JsonDocument &doc);

} // namespace fw::settings
