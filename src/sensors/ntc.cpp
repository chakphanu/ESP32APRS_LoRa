#include "ntc.h"
#include "board/profile.h"
#include <cmath>

double getTempNTC(double Vout)
{
    constexpr double seriesResistor = 10000.0;
    constexpr double nominalResistance = 10000.0;
    constexpr double nominalTemperature = 298.15;
    // Every NTC is taken for one like that of the fan, an NCP18XH103F03RB (10k, B25/50 = 3380 K)
    // on the low side.
    const double resistance = fw::board::hasFan ? seriesResistor * (3300 - Vout) / Vout
                                         : seriesResistor * Vout / (3300 - Vout);
    constexpr double beta = fw::board::hasFan ? 3380.0 : 3950.0;
    // Simplified Steinhart equation, using the thermistor's B parameter.
    const double kelvin = 1 / (1 / nominalTemperature + std::log(resistance / nominalResistance) / beta);
    return kelvin - 273.15F;
}
