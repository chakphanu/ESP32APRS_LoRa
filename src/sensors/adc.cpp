#include "adc.h"
#include "devices.h"
#include "board/power_state.h"
#include <Arduino.h>
#include <cmath>

double getTempNTC(double Vout)
{
    constexpr double seriesResistor = 10000.0;
    constexpr double nominalResistance = 10000.0;
    constexpr double nominalTemperature = 298.15;
#if defined(T_BEAM_S3_1W)
    const double resistance = seriesResistor * (3300 - Vout) / Vout;
    constexpr double beta = 3380.0; // NCP18XH103F03RB (10k, B25/50 = 3380 K)
#else
    const double resistance = seriesResistor * Vout / (3300 - Vout);
    constexpr double beta = 3950.0;
#endif
    // Simplified Steinhart equation, using the thermistor's B parameter.
    const double kelvin = 1 / (1 / nominalTemperature + std::log(resistance / nominalResistance) / beta);
    return kelvin - 273.15F;
}

namespace fw::sensor {

bool readAdc(const Reading &reading)
{
    analogReadResolution(12);
    analogSetAttenuation(ADC_11db);

    // Every cache entry comes from an accepted row in this transaction.
    // Distinct pins are sampled in the order of their first accepted row.
    struct AdcSample {
        uint16_t pin;
        uint32_t millivolts;
    };
    AdcSample samples[SENSOR_NUMBER];
    int count = 0;

    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        if (!reading.accepts(i))
            continue;
        const auto &sensor = reading.inputs.sensor[i];
        int sample = 0;
        while (sample < count && samples[sample].pin != sensor.address)
            ++sample;
        if (sample == count)
        {
            const uint32_t raw = analogReadMilliVolts(sensor.address);
            samples[count++] = {sensor.address, raw};
        }

        const double millivolts = samples[sample].millivolts;
        if (sensor.type == SENSOR_TEMPERATURE || sensor.type == SENSOR_WATER_TEMPERATURE)
        {
            TempNTC = getTempNTC(millivolts);
            reading.sample(i, TempNTC);
        }
        else
        {
            reading.sample(i, millivolts);
        }
    }
    return true;
}

} // namespace fw::sensor
