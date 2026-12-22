#pragma once

#include <cstddef>
#include <cstdint>

struct Config_Struct;

namespace fw::settings {

// What every number of a sensor row means is fixed since these versions of the file:
// 0 the INA219 gave mA and mW, an ADS1115 counts, a CCS811 ppb, and units were free
// 1 only lab builds: the INA219 gives A and W
// 2 only lab builds: one unit per type, see sensors/quantity.h
// 3 a counter gives pulses per second and no longer pulses per read
constexpr int sensorUnitsVersion = 3;

// Why the user should look at a row after the update, the weightiest first. The numbers
// are in the file.
enum class SensorNote : uint8_t {
    None = 0,
    NumberChanged = 1, // On the air or in the logs.
    CameBack = 3,      // Older firmware has saved a row of this version.
    Unconverted = 4,   // The unit is not known, does not fit, or the user has an own factor.
    TypeChanged = 5,
    UnitGuessed = 6,   // From the size of the factor or from the weather field.
    UnitCut = 8,
};

// Room for the longest unit of the table. In the file the mark follows, since older
// firmware keeps the texts of a row but drops the version.
constexpr size_t unitBytes = 7;
constexpr char unitMark[] = "\302\240"; // A space that no page and no older firmware writes.

// Copies at most unitBytes and a 0, and cuts between two characters. True if it was too long.
bool copyUnit(char *out, const char *unit);

// Brings the sensor rows of a file with an older version to the units of this one, and with
// them the telemetry channels, so that the packets stay the same wherever that is possible.
// markedRows has a bit for each row with the mark. The result depends on nothing else.
void normalizeSettings(Config_Struct &settings, int version, uint16_t markedRows);

} // namespace fw::settings
