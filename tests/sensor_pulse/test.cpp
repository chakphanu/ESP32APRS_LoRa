#include "../sensor_rows/hal.h"

#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>

using namespace fw::sensor;

static SensorInputs inputs{};
static SensorCore core(sen);
static unsigned long count0;

static void setupRow(int row, uint8_t port, uint16_t type, int pin)
{
    auto &sensor = inputs.sensor[row];
    sensor.enable = true;
    sensor.port = port;
    sensor.type = type;
    sensor.address = pin;
    sensor.eqns[1] = 1;
}

static void sampleRow(int trigger)
{
    ++now_ms;
    Ticket ticket;
    assert(core.issueRead(trigger, now_ms, measurementTargets(inputs, trigger), now_ms, ticket));
    const Reading reading(inputs, core, ticket);
    assert(readDevice(reading));
    assert(core.finishRead(ticket, inputs.sensor[trigger].samplerate, true, now_ms));
}

static void sample()
{
    sampleRow(0);
    count0 += sen[0].sample;
    sampleRow(1);
}

static void pulseDuringSample()
{
    clockHook = nullptr;
    interrupts[3]();
}

int main()
{
    setupRow(0, PORT_CNT_0, SENSOR_NONE, 3);
    setupRow(1, PORT_CNT_1, SENSOR_RAIN, 4);
    setupRow(2, PORT_LOGIC, SENSOR_NONE, 5);
    setupRow(7, PORT_CNT_0, SENSOR_RAIN, 7);
    setupRow(9, PORT_LOGIC, SENSOR_NONE, 9);
    makeReady(core, inputs, 0x287);
    assert(interrupts[3] && interrupts[4] && interrupts[7]);
    assert(measurementTargets(inputs, 7) == 1);
    assert(measurementTargets(inputs, 9) == 4);
    interrupts[3]();
    sampleRow(9);
    assert(sen[2].sample == 1 && !sen[9].visable);

    // A pulse arriving while the adapter captures the sample timestamp must
    // be outside the drain's critical section and stay for the next sample.
    clockHook = pulseDuringSample;
    sampleRow(7);
    assert(sen[0].sample == 1 && !sen[7].visable);
    assert(clockHook == nullptr);
    sample();
    assert(count0 == 1 && sen[1].sample == 0);
    count0 = 0;

    // A canceled or already resolved ticket must not consume an edge.
    Ticket canceled;
    ++now_ms;
    assert(core.issueRead(0, now_ms, 1, now_ms, canceled));
    const Reading stale(inputs, core, canceled);
    assert(core.cancel(canceled, now_ms));
    interrupts[7]();
    assert(!readDevice(stale));
    sampleRow(0);
    assert(sen[0].sample == 1);
    Ticket once;
    ++now_ms;
    assert(core.issueRead(0, now_ms, 1, now_ms, once));
    const Reading reading(inputs, core, once);
    interrupts[3]();
    assert(readDevice(reading));
    interrupts[7]();
    assert(!readDevice(reading));
    assert(core.finishRead(once, 0, true, now_ms));
    sampleRow(0);
    assert(sen[0].sample == 1);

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
