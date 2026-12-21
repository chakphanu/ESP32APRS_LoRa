#include "sensors/fan.h"
#include "board/analog_pins.h"
#include "board/adc.h"
#include "board/battery_state.h"
#include "board/fan_pwm.h"
#include <Arduino.h>
#include <cassert>
#include <cstdio>

namespace {

uint32_t adcMv = 1650;
unsigned reads = 0;
unsigned writes = 0;
unsigned attaches = 0;
unsigned kicks = 0;
bool owned = false;
bool loseDuringKick = false;
uint8_t writtenDuty = 0;
float publishedTemperature = 0;

} // namespace

namespace fw::board {

bool readAdcMillivolts(uint16_t pin, uint32_t &out)
{
    mock::outsideCritical();
    assert(pin == fanAdcPin && pin == 14);
    ++reads;
    if (reads == 2)
    {
        const auto fan = sensor::fanSnapshot();
        assert(fan.ready && fan.duty == 0 && fan.temperature == publishedTemperature);
        // A synchronous adapter call still owns this sample. Even an
        // unexpected reentrant call must not start a new operation.
        const auto beforeWrites = writes;
        const auto beforeAttaches = attaches;
        fanStop();
        sensor::fanInit();
        fanTask();
        const auto after = sensor::fanSnapshot();
        assert(writes == beforeWrites && attaches == beforeAttaches && reads == 2);
        assert(after.ready == fan.ready && after.duty == fan.duty &&
               after.temperature == fan.temperature);
    }
    out = adcMv;
    return true;
}

void publishNtcTemperature(float temperature)
{
    mock::outsideCritical();
    publishedTemperature = temperature;
}

bool fanPwmOwned()
{
    mock::outsideCritical();
    return owned;
}

bool ensureFanPwm()
{
    mock::outsideCritical();
    if (owned)
        return true;
    ++attaches;
    owned = true;
    return true;
}

bool writeFanPwm(uint8_t duty)
{
    mock::outsideCritical();
    // Like the real adapter, do not touch the output after ownership loss.
    if (!owned)
        return false;
    ++writes;
    writtenDuty = duty;
    return true;
}

} // namespace fw::board

void mock::delay(unsigned long ms)
{
    outsideCritical();
    assert(ms == 500);
    ++kicks;
    const auto fan = fw::sensor::fanSnapshot();
    assert(!fan.ready && fan.duty == 100 && fan.temperature == publishedTemperature);
    const auto beforeWrites = writes;
    const auto beforeAttaches = attaches;
    const auto beforeReads = reads;
    fanStop();
    fw::sensor::fanInit();
    fanTask();
    assert(writes == beforeWrites && attaches == beforeAttaches && reads == beforeReads);
    if (loseDuringKick)
        owned = false;
    now += static_cast<uint32_t>(ms);
}

int main()
{
    fw::sensor::fanInit();
    assert(attaches == 1 && writes == 1 && !fw::sensor::fanSnapshot().ready);
    fanTask();
    assert(reads == 1 && writes == 1 && fw::sensor::fanSnapshot().ready);
    // A healthy poll before the deadline only observes the existing owner.
    mock::now = 999;
    const auto healthyEntries = mock::criticalEntries;
    fanTask();
    assert(reads == 1 && writes == 1 && mock::criticalEntries == healthyEntries);
    adcMv = 2150;
    mock::now = 1000;
    loseDuringKick = true;
    fanTask();
    // The kick was confirmed before the binding disappeared. The target
    // command failed and must not replace that last successful duty.
    auto fan = fw::sensor::fanSnapshot();
    assert(reads == 2 && kicks == 1 && writes == 2 && writtenDuty == 100);
    assert(!fan.ready && fan.duty == 100 && fan.temperature == publishedTemperature);
    assert(mock::now == 1500);
    const auto faultEntries = mock::criticalEntries;
    fanTask();
    assert(reads == 2 && attaches == 1 && mock::criticalEntries == faultEntries);
    mock::now = 2000;
    loseDuringKick = false;
    fanTask();
    fan = fw::sensor::fanSnapshot();
    assert(reads == 3 && kicks == 2 && attaches == 2 && writes == 4 && writtenDuty == 34);
    assert(fan.ready && fan.duty == 34 && getFanDuty() == 34 &&
           getFanTemperature() == publishedTemperature);

    // The loop owns stop only after the worker parks. A failed stop
    // keeps the previous successfully applied value and clears readiness.
    owned = false;
    fanStop();
    fan = fw::sensor::fanSnapshot();
    assert(!fan.ready && fan.duty == 34 && writes == 4);
    fw::sensor::fanInit();
    assert(attaches == 3 && writes == 5 && writtenDuty == 0);
    assert(!fw::sensor::fanSnapshot().ready && getFanDuty() == 0);
    std::puts("Fan adapter snapshot, spin-up loss, retry and lock boundaries passed");
}
