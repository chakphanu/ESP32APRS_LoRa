#pragma once

#include "config.h"
#include "sensor.h"
#include "sensors/quantity.h"

// The parts that defaultConfig() has in common with the boards.
namespace fw::settings {

template <size_t N> void setText(char (&to)[N], const char *from) { strlcpy(to, from, N); }

// Averages over ten minutes, and the factor is for the value that the driver gives.
inline void setSensor(SensorInfo &row, bool enable, uint8_t port, uint16_t address, uint16_t type,
                      const char *name, float factor = 1, uint16_t sampleSeconds = 10)
{
    row.enable = enable;
    row.port = port;
    row.address = address;
    row.samplerate = sampleSeconds;
    row.averagerate = 600;
    row.eqns[0] = 0;
    row.eqns[1] = factor;
    row.eqns[2] = 0;
    row.type = type;
    setText(row.parm, name);
    setText(row.unit, sensor::unitText(sensor::quantityOf(type).unit));
}

// What the board of this build has in another way than the others.
void setBoardDefaults(Configuration &config);

} // namespace fw::settings
