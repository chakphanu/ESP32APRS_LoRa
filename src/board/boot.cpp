#include <Arduino.h>
#include "main.h"
#include "board/boot.h"
#include "board/adc.h"
#include "board/boot_pin.h"
#include "board/power.h"
#include "board/profile.h"

namespace {

template <typename Action>
void forEachPin(fw::board::PinMask pins, Action action)
{
    for (int pin = 0; pins; ++pin, pins >>= 1)
        if (pins & 1)
            action(pin);
}

constexpr bool powerNeedsSettings = fw::board::profile.pmuReset >= 0;

} // namespace

void initEarlyHardware()
{
    // pinMode(9, INPUT_PULLUP); // BOOT Button
    constexpr const fw::board::Profile &board = fw::board::profile;
    if (board.leds.rx >= 0)
        pinMode(board.leds.rx, OUTPUT);
    if (board.leds.tx >= 0)
        pinMode(board.leds.tx, OUTPUT);

    if constexpr (board.cpuMhz > 0)
        setCpuFrequencyMhz(board.cpuMhz);
    if constexpr (!powerNeedsSettings)
        setupPower();

    forEachPin(board.inputs, [](int pin) { pinMode(pin, INPUT); });
    if (!fw::board::prepareAnalogPins())
        log_e("Could not prepare the battery input");
    forEachPin(board.low, [](int pin) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    });
}

void initPowerAfterSettings()
{
    if constexpr (powerNeedsSettings)
        setupPower();
}

void initBoardPins()
{
    if constexpr (fw::feature::buoy) // Its LED is on the pin of the button.
    {
        pinMode(BOOT_PIN, OUTPUT_OPEN_DRAIN);
        digitalWrite(BOOT_PIN, LOW);
    }
    forEachPin(fw::board::profile.pullUps, [](int pin) { pinMode(pin, INPUT_PULLUP); });
}
