#include "adc.h"
#include "devices.h"
#include "board/power_state.h"
#include "board/adc.h"
#include "board/analog_pins.h"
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

bool syncAdcInputs(const SensorInputs &inputs)
{
    uint64_t requested = 0;
    uint64_t reserved = inputs.controlPins;
    // A requested DE, counter or logic input cannot displace a fixed
    // analog input or gate. Genuine conflicts with RF or power still apply.
    const auto reserveDigital = [&](int pin) {
        if (pin >= 0 && pin < 64 && pin != board::batteryAdcPin &&
            pin != board::fanAdcPin && pin != board::batteryGatePin)
            reserved |= uint64_t{1} << pin;
    };
    if (inputs.serial.modbusChannel > 0)
        reserveDigital(inputs.modbus_de_gpio);
    for (const auto &row : inputs.sensor)
    {
        if (!row.enable || row.address >= 64)
            continue;
        if (row.port == PORT_ADC)
            requested |= uint64_t{1} << row.address;
        else if (row.port == PORT_CNT_0 || row.port == PORT_CNT_1 || row.port == PORT_LOGIC)
            reserveDigital(row.address);
    }
    return board::setAdcInputs(requested, reserved);
}

bool readAdc(const Reading &reading)
{
    // Every cache entry comes from an accepted row in this transaction.
    // Distinct pins are sampled in the order of their first accepted row.
    struct AdcSample {
        uint16_t pin;
        bool valid;
        uint32_t millivolts;
    };
    static_assert(sizeof(AdcSample) == 8, "ADC sample must fit the existing cache");
    AdcSample samples[SENSOR_NUMBER];
    int count = 0;
    bool triggerSucceeded = true;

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
            auto &entry = samples[count++];
            entry.pin = sensor.address;
            entry.millivolts = 0;
            entry.valid = fw::board::readAdcMillivolts(entry.pin, entry.millivolts);
        }

        const auto &entry = samples[sample];
        const bool thermistor = sensor.type == SENSOR_TEMPERATURE ||
                                sensor.type == SENSOR_WATER_TEMPERATURE;
        if (!entry.valid || (thermistor && (entry.millivolts == 0 || entry.millivolts >= 3300)))
        {
            reading.fail(i);
            if (i == reading.trigger())
                triggerSucceeded = false;
        }
        else if (thermistor)
        {
            const float temperature = getTempNTC(entry.millivolts);
            if (reading.sample(i, temperature))
                TempNTC = temperature;
        }
        else
        {
            reading.sample(i, entry.millivolts);
        }
    }
    return triggerSucceeded;
}

} // namespace fw::sensor
