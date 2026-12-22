#include <Arduino.h>
#include "main.h"
#include "board/boot.h"
#include "board/adc.h"
#include "board/boot_pin.h"
#include "board/power.h"
#include "board/profile.h"

#ifdef PCF85063
#include "pcf85063.h"
#include "pmu_pins.h"
#endif

namespace {

template <typename Action>
void forEachPin(fw::board::PinMask pins, Action action)
{
    for (int pin = 0; pins; ++pin, pins >>= 1)
        if (pins & 1)
            action(pin);
}

} // namespace

void initEarlyHardware()
{
    // pinMode(9, INPUT_PULLUP); // BOOT Button
    constexpr const fw::board::Profile &board = fw::board::profile;
    if (board.leds.rx >= 0)
        pinMode(board.leds.rx, OUTPUT);
    if (board.leds.tx >= 0)
        pinMode(board.leds.tx, OUTPUT);

// pinMode(0, INPUT);
// pinMode(1, INPUT);
//  Set the CPU frequency to 80 MHz for power optimization
// setCpuFrequencyMhz(80);
#ifdef NAWS4
    setCpuFrequencyMhz(160);
#endif

#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2) || defined(NAWS4)
    setupPower();
#endif

    forEachPin(board.inputs, [](int pin) { pinMode(pin, INPUT); });
    if (!fw::board::prepareAnalogPins())
        log_e("Could not prepare the battery input");
    forEachPin(board.low, [](int pin) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, LOW);
    });
}

#ifdef PCF85063
void restoreRtcClock()
{
    // PCF85063 RTC shares the PMU I2C bus (Wire) and restores the clock at boot
    fw::bus::I2cDevice device;
#ifdef NAWS4
    device = fw::bus::I2cDevice::approved(PMU_I2C_CONTROLLER, PCF85063_I2C_ADDRESS);
#endif
    if (pcf85063Begin(device))
    {
        if (pcf85063LoadSystemTime())
        {
            // now() is valid from boot, so start the uptime reference here
            if (systemUptime == 0)
                systemUptime = time(NULL);
            struct tm tmstruct;
            getLocalTime(&tmstruct, 100);
            log_d("PCF85063 RTC time loaded: %04d-%02d-%02d %02d:%02d:%02d UTC",
                  tmstruct.tm_year + 1900, tmstruct.tm_mon + 1, tmstruct.tm_mday,
                  tmstruct.tm_hour, tmstruct.tm_min, tmstruct.tm_sec);
        }
        else
        {
            log_d("PCF85063 RTC has no valid time");
        }
    }
}
#endif

void initBoardPins()
{
#ifdef BUOY
    pinMode(BOOT_PIN, OUTPUT_OPEN_DRAIN);
    digitalWrite(BOOT_PIN, LOW);
    timeLEDoff = 500;
    timeLEDon = 10;
#endif
    forEachPin(fw::board::profile.pullUps, [](int pin) { pinMode(pin, INPUT_PULLUP); });
}
