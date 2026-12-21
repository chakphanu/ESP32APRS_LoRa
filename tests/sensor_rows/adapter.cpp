#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "../../src/sensors/inputs.h"

static uint32_t nowMs;
static unsigned clockReads;
static bool advancingClock;
static unsigned long millis()
{
    ++clockReads;
    const uint32_t sample = nowMs;
    if (advancingClock)
        ++nowMs;
    return sample;
}

SensorData sen[SENSOR_NUMBER];

struct ModbusMaster
{
    static constexpr uint8_t ku8MBSuccess = 0;
    uint8_t status = ku8MBSuccess;
    unsigned reads = 0;
    unsigned valuesRead = 0;
    const uint16_t registers[5] = {101, 202, 303, 347, 654};

    uint8_t readHoldingRegisters(int address, int length)
    {
        assert(address == 0x0006 && length == 5);
        ++reads;
        return status;
    }

    uint16_t getResponseBuffer(unsigned index)
    {
        assert(index < 5);
        valuesRead |= 1U << index;
        return registers[index];
    }
};

#include "adapter.inc"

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

int main(int argc, char **argv)
{
    advancingClock = argc == 2 && std::strcmp(argv[1], "clock") == 0;
    SensorInputs inputs{};
    const uint16_t types[] = {SENSOR_HUMIDITY, SENSOR_PM25, SENSOR_TVOC, SENSOR_TEMPERATURE, SENSOR_PM100};
    // Equation 0.5*x*x - 2*x + 3 applied after the original register scaling.
    const double expected[] = {2010.78, 20001, 4901.5, 535.645, 45301.5};
    for (int i = 0; i < 5; ++i)
    {
        auto &cfg = inputs.sensor[i];
        cfg.enable = true;
        cfg.type = types[i];
        cfg.port = PORT_M702;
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

    ModbusMaster node;
    nowMs = 2500;
    assert(getM702Modbus(inputs, node));
    assert(node.reads == 1 && node.valuesRead == 31);
    for (int i = 0; i < 5; ++i)
        checkSample(sen[i], expected[i], 2500 + (advancingClock ? i : 0), i + 1);
    for (int i = 5; i < SENSOR_NUMBER; ++i)
        assert(!sen[i].visable && sen[i].timeSample == 0);
    if (advancingClock)
        assert(clockReads == 5);

    node.status = 1;
    node.valuesRead = 0;
    const unsigned before = clockReads;
    assert(!getM702Modbus(inputs, node));
    assert(node.reads == 2 && node.valuesRead == 0 && clockReads == before);
    for (int i = 0; i < 5; ++i)
        checkSample(sen[i], expected[i], 2500 + (advancingClock ? i : 0), i + 1);

    node.status = ModbusMaster::ku8MBSuccess;
    for (auto &cfg : inputs.sensor)
        cfg.enable = false;
    inputs.sensor[7].enable = true;
    assert(getM702Modbus(inputs, node));
    assert(node.reads == 3 && node.valuesRead == 0 && clockReads == before);

    // Both adapter entry points use the same time snapshot and equation.
    nowMs = 7000;
    auto &cfg = inputs.sensor[8];
    cfg = inputs.sensor[0];
    cfg.samplerate = 3;
    assert(sensorUpdate(inputs, 8, -2.0));
    checkSample(sen[8], 9.0, 7000, 3);
    assert(sensorUpdateSum(inputs, 8, -2.0));
    assert(sen[8].sample == 18.0 && sen[8].sum == 9.0 && sen[8].average == 9.0);
    assert(sen[8].counter == 1 && sen[8].timeSample == 7000 + unsigned(advancingClock));
    assert(sen[8].timeTick == sen[8].timeSample + 3000);
    if (advancingClock)
        assert(clockReads == before + 2);
    const unsigned validReads = clockReads;
    assert(!sensorUpdate(inputs, -1, 0) && !sensorUpdateSum(inputs, -1, 0));
    assert(!sensorUpdate(inputs, SENSOR_NUMBER, 0) && !sensorUpdateSum(inputs, SENSOR_NUMBER, 0));
    assert(clockReads == validReads);
    puts("Sensor row adapters passed");
}
