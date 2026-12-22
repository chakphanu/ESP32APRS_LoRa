#pragma once

struct Config_Struct;

namespace fw::settings {

// Older firmware read the INA219 in mA and mW, and users made up for units with the
// factors of a row. Current is now in A and power in W. Converts the settings of
// such a file and tells whether it changed something. Only rows that are clearly
// such a case change. The number that a telemetry channel sends stays the same.
bool convertSensorUnits(Config_Struct &settings);

} // namespace fw::settings
