#include "../sensor_rows/hal.h"
#include "../../src/sensors/pulse.h"
#include "config/standby_delay.h"

#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <thread>

using namespace fw::sensor;

static SensorInputs inputs{};
static SensorCore core(sen);
static unsigned long count0, read0; // The pulses of counter 0, and the time of its last read.

static void setupRow(int row, uint8_t port, uint16_t type, int pin)
{
    auto &sensor = inputs.sensor[row];
    sensor.enable = true;
    sensor.port = port;
    sensor.type = type;
    sensor.address = pin;
    sensor.eqns[1] = 1;
}

static void sampleRow(int trigger, unsigned afterMs = 1000)
{
    now_ms += afterMs;
    Ticket ticket;
    assert(core.issueRead(trigger, now_ms, measurementTargets(inputs, trigger), now_ms, ticket));
    const Reading reading(inputs, core, ticket);
    assert(readDevice(reading));
    assert(core.finishRead(ticket, inputs.sensor[trigger].samplerate, true, now_ms));
}

// How many pulses the rate in row 0 stands for.
static unsigned long pulses0()
{
    const unsigned long pulses = std::lround(sen[0].sample * (now_ms - read0) / 1000);
    read0 = now_ms;
    return pulses;
}

static void sample()
{
    sampleRow(0);
    count0 += pulses0();
    sampleRow(1);
}

static void pulseDuringSample()
{
    clockHook = nullptr;
    interrupts[3]();
}

int main()
{
    fw::settings::publishStandbyDelay(60);
    setupRow(0, PORT_CNT_0, SENSOR_NONE, 3);
    setupRow(1, PORT_CNT_1, SENSOR_RAIN, 4);
    setupRow(2, PORT_LOGIC, SENSOR_NONE, 5);
    setupRow(7, PORT_CNT_0, SENSOR_RAIN, 7);
    setupRow(9, PORT_LOGIC, SENSOR_NONE, 9);
    makeReady(core, inputs, 0x287);
    assert(interrupts[3] && interrupts[4] && interrupts[7]);
    assert(measurementTargets(inputs, 7) == 1);
    assert(measurementTargets(inputs, 9) == 4);
    read0 = now_ms; // Attached.
    interrupts[3]();
    sampleRow(9);
    assert(sen[2].sample == 1 && !sen[9].visable);

    // A pulse arriving while the adapter captures the sample timestamp must
    // be outside the drain's critical section and stay for the next sample.
    clockHook = pulseDuringSample;
    sampleRow(7);
    assert(pulses0() == 1 && !sen[7].visable);
    assert(clockHook == nullptr);
    sample();
    assert(count0 == 1 && sen[1].sample == 0);
    count0 = 0;

    // Less than a second is too short for a rate. The read is good and the pulse waits.
    sampleRow(0);
    assert(pulses0() == 0);
    interrupts[3]();
    sampleRow(0, 999);
    assert(sen[0].sample == 0);
    sampleRow(0, 1);
    assert(sen[0].sample == 1 && pulses0() == 1);

    // A canceled or already resolved ticket must not consume an edge.
    Ticket canceled;
    now_ms += 1000;
    assert(core.issueRead(0, now_ms, 1, now_ms, canceled));
    const Reading stale(inputs, core, canceled);
    assert(core.cancel(canceled, now_ms));
    interrupts[7]();
    assert(!readDevice(stale));
    sampleRow(0);
    assert(pulses0() == 1);
    Ticket once;
    now_ms += 1000;
    assert(core.issueRead(0, now_ms, 1, now_ms, once));
    const Reading reading(inputs, core, once);
    interrupts[3]();
    assert(readDevice(reading));
    interrupts[7]();
    assert(!readDevice(reading));
    assert(core.finishRead(once, 0, true, now_ms));
    assert(pulses0() == 1);
    sampleRow(0);
    assert(pulses0() == 1);

    // The worker starts again after a sleep. A rate has only the pulses since then, but the
    // rain gets those from before too, and each of them once.
    for (int i = 0; i < 5; ++i)
        interrupts[3](), interrupts[4]();
    const double rain = sen[1].sample;
    now_ms += 700000;
    restartPulseTimes();
    read0 = now_ms;
    interrupts[3](), interrupts[3](), interrupts[4]();
    sampleRow(0, 4000);
    assert(sen[0].sample == 0.5 && pulses0() == 2);
    sampleRow(1);
    assert(sen[1].sample == rain + 6);
    sampleRow(1);
    assert(sen[1].sample == rain + 6);
    sampleRow(0);
    assert(pulses0() == 0);

    // The first rate stands for a whole period, so it takes the period or ten seconds.
    restartPulseTimes();
    read0 = now_ms;
    interrupts[3]();
    SensorInfo wind = inputs.sensor[0];
    const auto shortest = [&](uint16_t seconds, uint32_t wanted) {
        wind.samplerate = seconds;
        return tooEarlyForRate(wind, now_ms + wanted - 1) && !tooEarlyForRate(wind, now_ms + wanted);
    };
    assert(shortest(0, 1000) && shortest(1, 1000) && shortest(5, 5000) && shortest(60, 10000) && shortest(65535, 10000));
    assert(!tooEarlyForRate(inputs.sensor[1], now_ms)); // The rain has no rate.
    sampleRow(0);
    assert(pulses0() == 1 && shortest(0, 1000) && shortest(60, 1000) && shortest(65535, 1000));
    sampleRow(1);
    sampleRow(0);

    // The same pin for the rain and then for the wind: the time goes on from the last read.
    inputs.sensor[1].type = SENSOR_WIND_SPD;
    interrupts[4]();
    const unsigned long read1 = now_ms - 1000; // By the last sampleRow(1).
    sampleRow(1, 3000);
    assert(sen[1].sample == 1000.0 / (now_ms - read1));
    inputs.sensor[1].type = SENSOR_RAIN;
    sen[1].sample = 0;

    // A device that sleeps soon is not awake for ten seconds. It still gives a first rate, from
    // half of the time that it is awake, and never from less than a second.
    wind.samplerate = 60;
    for (const auto &[standby, wanted] : {std::pair<uint16_t, uint32_t>{0, 1000}, {1, 1000}, {8, 4000}, {19, 9500}, {20, 10000}})
    {
        fw::settings::publishStandbyDelay(standby);
        restartPulseTimes();
        assert(tooEarlyForRate(wind, now_ms + wanted - 1) && !tooEarlyForRate(wind, now_ms + wanted));
    }
    fw::settings::publishStandbyDelay(8);
    restartPulseTimes();
    read0 = now_ms;
    interrupts[3](), interrupts[3]();
    sampleRow(0, 4000);
    assert(sen[0].sample == 0.5 && pulses0() == 2);
    fw::settings::publishStandbyDelay(60);

    constexpr unsigned count = 100000;
    std::atomic<bool> done{false};
    std::thread producer([&] {
        for (unsigned i = 0; i < count; ++i)
        {
            interrupts[3]();
            interrupts[4]();
        }
        done = true;
    });
    while (!done)
        sample();
    producer.join();
    sample();
    assert(count0 == count && sen[1].sample == count);
    assert(!sen[7].visable && !sen[9].visable);
    puts("Pulse snapshots passed: 100000 per channel");
}
