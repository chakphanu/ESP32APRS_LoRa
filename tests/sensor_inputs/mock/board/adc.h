#pragma once

#include <Arduino.h>
#include "board/analog_pins.h"

namespace fw::board {

enum class BatteryUse : uint8_t { Maintenance, Sensor };

// Keep the legacy mock I/O point so existing host and QEMU fixtures still
// observe conversions. Tests can alter the result after that I/O point.
inline bool (*adcReadHook)(uint16_t, uint32_t &) = nullptr;
inline bool (*adcInputsHook)(uint64_t, uint64_t) = nullptr;
inline bool (*adcResumeHook)() = nullptr;

inline bool prepareAnalogPins() { return true; }
inline bool initializeAdc() { return true; }

inline bool readAdcMillivolts(uint16_t pin, uint32_t &out)
{
    uint32_t value = analogReadMilliVolts(pin);
    if (adcReadHook && !adcReadHook(pin, value))
        return false;
    if (pin >= 64)
        return false;
    out = value;
    return true;
}

inline bool readBatteryMillivolts(BatteryUse use, uint32_t &out)
{
    if (batteryAdcPin < 0)
        return false;
    if (batteryGatePin >= 0)
    {
        digitalWrite(batteryGatePin, HIGH);
        if (use == BatteryUse::Sensor)
            delay(10);
    }
    const bool success = readAdcMillivolts(batteryAdcPin, out);
    if (batteryGatePin >= 0 && use == BatteryUse::Sensor)
        digitalWrite(batteryGatePin, LOW);
    return success;
}

inline bool availableForDigitalInput(uint16_t pin)
{
    return pin < 64 && pin != batteryAdcPin && pin != fanAdcPin && pin != batteryGatePin;
}

inline bool resumeAnalogPins()
{
    return !adcResumeHook || adcResumeHook();
}

inline bool setAdcInputs(uint64_t requested, uint64_t reserved)
{
    return !adcInputsHook || adcInputsHook(requested, reserved);
}

} // namespace fw::board
