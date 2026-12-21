#include "Arduino.h"
#include "config.h"
#include "board/power.h"
#include "board/power_state.h"
#include "board/pmu.h"

#include <cassert>
#include <cstdio>
#include <vector>

Settings config;
bool pwr_status = true;

enum class Operation { PinMode, Write, Backlight, FanStop, RailEnable, RailDisable };
struct Entry
{
    Operation operation;
    int pin;
    int value;
};
static std::vector<Entry> trace;
static unsigned logs = 0;
void boardLog() { ++logs; }

#ifdef NAWS4
XPowersAXP152 PMU;
FakeWire Wire;

void delay(unsigned long) {}
bool XPowersAXP152::enableRail(unsigned rail)
{
    trace.push_back({Operation::RailEnable, static_cast<int>(rail), 0});
    return static_cast<int>(rail) != failedRail;
}
void XPowersAXP152::disableRail(unsigned rail)
{
    trace.push_back({Operation::RailDisable, static_cast<int>(rail), 0});
}
#endif

void pinMode(int pin, int mode)
{
    assert(pin >= 0);
    trace.push_back({Operation::PinMode, pin, mode});
}
void digitalWrite(int pin, int level)
{
    assert(pin >= 0);
    trace.push_back({Operation::Write, pin, level});
}
void ledcWrite(int pin, uint32_t duty)
{
    trace.push_back({Operation::Backlight, pin, static_cast<int>(duty)});
}
void fanStop()
{
    trace.push_back({Operation::FanStop, 0, 0});
}

static void checkControl(bool on, const PowerControl &control, uint8_t brightness, bool restored = false)
{
    size_t step = 0;
#ifdef T_BEAM_S3_1W
    if (!on)
        assert(trace.at(step++).operation == Operation::FanStop);
#endif
    const auto checkDisplay = [&] {
#ifdef ST7735_LED_K_Pin
        const auto &light = trace.at(step++);
        assert(light.operation == Operation::Backlight && light.pin == ST7735_LED_K_Pin);
        assert(light.value == (on ? brightness : 0));
#else
        (void)brightness;
#endif
    };
    if (!restored)
        checkDisplay();
#ifdef NAWS4
    if (PMU.online)
    {
        for (int rail = 0; rail < 5; ++rail)
        {
            const auto &entry = trace.at(step++);
            assert(entry.operation == (on ? Operation::RailEnable : Operation::RailDisable));
            assert(entry.pin == rail);
        }
    }
#endif
    if (control.gpio >= 0)
    {
        const auto &mode = trace.at(step++);
        assert(mode.operation == Operation::PinMode && mode.pin == control.gpio);
        assert(mode.value == (control.active ? OUTPUT : OUTPUT_OPEN_DRAIN));
        const auto &write = trace.at(step++);
        assert(write.operation == Operation::Write && write.pin == control.gpio);
        assert(write.value == (on == control.active ? HIGH : LOW));
    }
    if (restored)
        checkDisplay();
    assert(step == trace.size() && pwr_status == on);
}

int main()
{
#ifdef NAWS4
    assert(setupPower());
#endif
    for (int pin : {40, -1})
    {
        for (bool active : {true, false})
        {
            const PowerControl control{static_cast<int8_t>(pin), active};
            trace.clear();
            PowerOff(control);
            checkControl(false, control, 0);

            // Restore using the entered pin and polarity despite live edits.
            config.pwr_gpio = 17;
            config.pwr_active = !active;
            uint8_t nextRail = 0;
            trace.clear();
            assert(RestoreBoardRails(nextRail));
            const unsigned before = logs;
            PowerOnGPIO(control);
            assert(logs == before);
            PowerOnDisplay(99);
            checkControl(true, control, 99, true);
        }
    }

    // The original boot and shutdown APIs still operate on live settings.
    const PowerControl live{config.pwr_gpio, config.pwr_active};
    trace.clear();
    PowerOff();
    checkControl(false, live, 0);
    trace.clear();
    PowerOn();
    checkControl(true, live, config.disp_brightness);
#ifdef NAWS4
    // The checked board rail API stops on the first error and retries only
    // the unfinished rails. It cannot enable GPIO or publish power readiness.
    pwr_status = false;
    PMU.failedRail = 2;
    uint8_t nextRail = 0;
    trace.clear();
    assert(!RestoreBoardRails(nextRail));
    assert(nextRail == 2 && trace.size() == 3 && !pwr_status);
    for (int rail = 0; rail < 3; ++rail)
        assert(trace.at(rail).operation == Operation::RailEnable && trace.at(rail).pin == rail);
    PMU.failedRail = -1;
    trace.clear();
    assert(RestoreBoardRails(nextRail));
    assert(nextRail == 5 && trace.size() == 3 && !pwr_status);
    for (int rail = 2; rail < 5; ++rail)
        assert(trace.at(rail - 2).operation == Operation::RailEnable && trace.at(rail - 2).pin == rail);

    // Boards without an initialized PMU retain the GPIO-only boot/restore.
    PMU.online = false;
    assert(!setupPower());
    trace.clear();
    PowerOff();
    checkControl(false, live, 0);
    trace.clear();
    nextRail = 0;
    assert(RestoreBoardRails(nextRail) && nextRail == 0 && trace.empty());
    PowerOn();
    checkControl(true, live, config.disp_brightness);
#endif
    puts("Board power GPIO polarity, omitted GPIO, and legacy entry points passed");
}
