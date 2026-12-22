#include "hal.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fw::sensor;

static unsigned valuesRead;
static unsigned firstBufferClock;
static uint32_t firstBufferTime;
static void onIo(const char *kind, int index)
{
    if (std::strcmp(kind, "mb.buffer") != 0)
        return;
    assert(modbusActive && index >= 0 && index < 5);
    if (valuesRead == 0)
    {
        firstBufferClock = clockReads;
        firstBufferTime = now_ms;
    }
    else
    {
        assert(clockReads == firstBufferClock + valuesRead);
    }
    ++valuesRead;
}

static void checkSample(const SensorData &row, double expected, uint32_t sampleMs, uint16_t rate)
{
    assert(row.visable);
    assert(std::abs(row.sample - expected) < 1e-9);
    assert(std::abs(row.average - expected) < 1e-9);
    assert(row.sum == 0 && row.counter == 0);
    assert(row.timeSample == sampleMs);
    assert(row.timeAvg == sampleMs);
    assert(row.timeTick == sampleMs + uint32_t(rate) * 1000);
}

static void checkQuery()
{
    unsigned queries = 0;
    unsigned lengths = 0;
    for (const auto &e : events)
    {
        if (std::strcmp(e.kind, "mb.read") == 0)
        {
            assert(e.bus == 5 && e.value == 0x0006);
            ++queries;
        }
        if (std::strcmp(e.kind, "mb.length") == 0)
        {
            assert(e.bus == 5 && e.value == 5);
            ++lengths;
        }
    }
    assert(queries == 1 && lengths == 1);
    assert(!modbusActive && modbus.pre == nullptr && modbus.post == nullptr);
    events.clear();
}

int main(int argc, char **argv)
{
    advancingClock = argc == 2 && std::strcmp(argv[1], "clock") == 0;
    SensorInputs inputs{};
    inputs.modbus_de_gpio = -1;
    const uint16_t types[] = {SENSOR_HUMIDITY, SENSOR_PM25, SENSOR_TVOC, SENSOR_TEMPERATURE, SENSOR_PM100};
    // Register words 100..104 from slave 5. Temperature and humidity are
    // divided by ten before the equation 0.5*x*x - 2*x + 3.
    const double expected[] = {36.28, 4901.5, 4803, 35.445, 5001.0};
    for (int i = 0; i < 5; ++i)
    {
        auto &cfg = inputs.sensor[i];
        cfg.enable = true;
        cfg.type = types[i];
        cfg.port = PORT_M702;
        cfg.address = 5;
        cfg.samplerate = uint16_t(i + 1);
        cfg.averagerate = 1;
        cfg.eqns[0] = 0.5f;
        cfg.eqns[1] = -2.0f;
        cfg.eqns[2] = 3.0f;
    }
    inputs.sensor[5] = inputs.sensor[0];
    inputs.sensor[5].enable = false;
    inputs.sensor[6] = inputs.sensor[0];
    inputs.sensor[6].port = PORT_M701;
    inputs.sensor[7] = inputs.sensor[0];
    inputs.sensor[7].type = SENSOR_CO2;

    SensorCore core(sen);
    makeReady(core, inputs, 0x0df);
    Ticket ticket;
    io_hook = onIo;
    now_ms = 2500;
    assert(measurementTargets(inputs, 0) == 0x01f);
    assert(core.issueRead(0, now_ms, measurementTargets(inputs, 0), now_ms, ticket));
    const Reading first(inputs, core, ticket);
    assert(readDevice(first));
    assert(valuesRead == 5 && clockReads == firstBufferClock + 5);
    for (int i = 0; i < 5; ++i)
        checkSample(sen[i], expected[i], firstBufferTime + (advancingClock ? i : 0), i + 1);
    for (int i = 5; i < SENSOR_NUMBER; ++i)
        assert(!sen[i].visable && sen[i].timeSample == 0);
    checkQuery();
    assert(core.finishRead(ticket, 1, true, now_ms));
    assert(sen[0].timeTick == now_ms + 1000);

    modbus.result = 1;
    valuesRead = 0;
    now_ms = 10000;
    Ticket retry;
    assert(core.issueRead(0, now_ms, measurementTargets(inputs, 0), now_ms, retry));
    assert(!readDevice(Reading(inputs, core, retry)));
    assert(valuesRead == 0);
    checkQuery();
    assert(core.finishRead(retry, 1, false, now_ms));
    assert(sen[0].timeTick == now_ms + 30000);
    for (int i = 1; i < 5; ++i)
        checkSample(sen[i], expected[i], firstBufferTime + (advancingClock ? i : 0), i + 1);
    assert(std::abs(sen[0].sample - expected[0]) < 1e-9);

    modbus.result = ModbusMaster::ku8MBSuccess;
    for (auto &cfg : inputs.sensor)
        cfg.enable = false;
    inputs.sensor[7].enable = true;
    assert(core.acceptInputs(1U << 7, true, false, 0, 0, now_ms) == InputsOutcome::Accepted);
    Ticket empty;
    assert(measurementTargets(inputs, 7) == 0);
    assert(core.issueRead(7, now_ms, 0, now_ms, empty));
    assert(readDevice(Reading(inputs, core, empty)));
    assert(valuesRead == 0);
    checkQuery();
    assert(core.finishRead(empty, 1, true, now_ms));
    assert(!sen[7].visable && sen[7].timeTick == now_ms + 1000);

    now_ms = 7000;
    auto &cfg = inputs.sensor[8];
    cfg = inputs.sensor[0];
    cfg.enable = true;
    cfg.samplerate = 3;
    assert(core.acceptInputs((1U << 7) | (1U << 8), true, false, 0, 0, now_ms) == InputsOutcome::Accepted);
    Ticket direct;
    assert(core.issueRead(8, now_ms, 1U << 8, now_ms, direct));
    const Reading sample(inputs, core, direct);
    const unsigned validStart = clockReads;
    assert(!sample.accepts(-1) && !sample.publishRaw(-1, 0));
    assert(!sample.accepts(SENSOR_NUMBER) && !sample.publishRaw(SENSOR_NUMBER, 0, ReadingMode::Accumulate));
    assert(!sample.accepts(7) && !sample.publishRaw(7, 0));
    assert(clockReads == validStart);
    assert(sample.publishRaw(8, -2.0));
    checkSample(sen[8], 9.0, 7000, 3);
    assert(clockReads == validStart + 1);
    assert(!sample.publishRaw(8, -2.0, ReadingMode::Accumulate));
    checkSample(sen[8], 9.0, 7000, 3);
    assert(core.finishRead(direct, 3, true, now_ms));

    now_ms = 11000;
    Ticket rain;
    assert(core.issueRead(8, now_ms, 1U << 8, now_ms, rain));
    assert(!sample.publishRaw(8, -2.0));
    const unsigned before = clockReads;
    const auto time = now_ms;
    assert(Reading(inputs, core, rain).publishRaw(8, -2.0, ReadingMode::Accumulate));
    assert(clockReads == before + 1);
    assert(sen[8].sample == 13.0 && sen[8].average == 13.0 && sen[8].sum == 0);
    assert(sen[8].counter == 0 && sen[8].timeSample == time);
    assert(sen[8].timeTick == time + 3000);
    assert(core.finishRead(rain, 3, true, now_ms));
    puts("Sensor row adapters passed");
}
