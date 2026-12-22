/*
 Name:		ESP32IGate
 Created:	4-15-2024 14:27:23
 Author:	HS5TQA/Atten
 Github:	https://github.com/nakhonthai
 Facebook:	https://www.facebook.com/atten
 Support IS: host:aprs.dprns.com port:14580 or aprs.hs5tqa.ampr.org:14580
 Support IS monitor: http://aprs.dprns.com:14501 or http://aprs.hs5tqa.ampr.org:14501
*/

#include "local_inputs.h"
#include "board/digital_input.h"

namespace fw::sensor {
namespace {

// The worker retains this input between samples and across a warm wake.
constexpr uint16_t noPin = UINT16_MAX;
uint16_t heldPin = noPin;
bool releasePending = false;

uint16_t selectedPin(const SensorInputs &inputs, int row)
{
    if (row < 0)
        return noPin;
    const uint16_t pin = inputs.sensor[row].address;
    if (pin >= 64 || (digitalControlPins(inputs) & (uint64_t{1} << pin)))
        return noPin;
    return pin;
}

bool release()
{
    releasePending = !board::releaseLogicInput(heldPin);
    if (!releasePending)
        heldPin = noPin;
    return !releasePending;
}

} // namespace

bool releaseUnusedLogicInput(const SensorInputs &inputs)
{
    if (heldPin == noPin)
        return true;
    if (!releasePending && heldPin == selectedPin(inputs, firstEnabledSensor(inputs.sensor, PORT_LOGIC)))
        return true;
    return release();
}

bool readLogic(const Reading &reading)
{
    const int row = firstEnabledSensor(reading.inputs.sensor, PORT_LOGIC);
    if (!reading.canSample(row))
        return false;

    const uint16_t pin = selectedPin(reading.inputs, row);
    if (pin == noPin || (heldPin != noPin && heldPin != pin) ||
        (releasePending && !release())) {
        reading.fail(row);
        return false;
    }

    bool high = false;
    const bool claimed = heldPin == pin || board::claimLogicInput(pin);
    heldPin = pin;
    if (!claimed || !board::readLogicInput(pin, high)) {
        // A failed claim may leave a pin tag that still needs cleanup.
        release();
        reading.fail(row);
        return false;
    }
    return reading.publishRaw(row, high);
}

} // namespace fw::sensor
