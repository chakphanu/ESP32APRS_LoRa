#include "../../src/sensors/rows.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <initializer_list>
#include <type_traits>

using namespace fw::sensor;

static constexpr float identity[3] = {0, 1, 0};

static void checkEquation()
{
    const float coefficients[3] = {2, -3, 4};
    struct Case
    {
        double raw;
        double expected;
    };
    const Case cases[] = {{0, 4}, {1, 3}, {2, 6}, {-2, 18}, {0.5, 3}};
    for (const auto &item : cases)
    {
        SensorData row{};
        applyReading(row, 0, 0, coefficients, ReadingMode::Replace, item.raw, 1);
        assert(row.visable && row.sample == item.expected && row.average == item.expected);
        assert(row.counter == 0 && row.sum == 0 && row.timeAvg == 1);
    }
}

static void checkWindows()
{
    SensorData row{};
    applyReading(row, 1, 2, identity, ReadingMode::Replace, 4, 1000);
    assert(row.sample == 4 && row.sum == 4 && row.counter == 1);
    assert(row.timeSample == 1000 && row.timeTick == 2000 && row.timeAvg == 0 && row.sampleSeconds == 1);
    assert(!isDue(row, 2000) && isDue(row, 2001));
    applyReading(row, 1, 2, identity, ReadingMode::Replace, 8, 2000);
    assert(row.sample == 8 && row.sum == 12 && row.counter == 2 && row.timeAvg == 0);
    applyReading(row, 1, 2, identity, ReadingMode::Replace, 18, 2001);
    assert(row.sample == 18 && row.average == 10 && row.timeAvg == 2001);
    assert(row.counter == 0 && row.sum == 0);

    // Sample timestamps and trigger transaction completion are independent.
    finishRead(row, 1, true, 2155);
    assert(row.timeTick == 3155 && row.timeSample == 2001 && row.timeAvg == 2001);
    finishRead(row, 1, false, 4000);
    assert(row.timeTick == 34000 && row.timeSample == 2001 && row.timeAvg == 2001);
    assert(row.visable && row.sample == 18 && row.average == 10);
    assert(!isDue(row, 34000) && isDue(row, 34001));

    row = {};
    applyReading(row, 0, 0, identity, ReadingMode::Replace, 1, 0);
    assert(row.counter == 1 && row.sum == 1 && row.timeTick == 0);
    assert(!isDue(row, 0) && isDue(row, 1));
    applyReading(row, 0, 0, identity, ReadingMode::Replace, 3, 1);
    assert(row.average == 3 && row.counter == 0 && row.timeAvg == 1); // A window of 0 s holds one sample.
}

static void checkRain()
{
    SensorData row{};
    const float scaleTwo[3] = {0, 2, 0};
    const float scaleThree[3] = {0, 3, 0};
    applyReading(row, 1, 2, scaleTwo, ReadingMode::Accumulate, 3, 1000);
    assert(row.sample == 6 && row.sum == 6 && row.counter == 1 && row.average == 0);
    applyReading(row, 1, 2, scaleTwo, ReadingMode::Accumulate, 2, 2001);
    assert(row.sample == 10 && row.average == 5 && row.sum == 0);
    applyReading(row, 1, 2, scaleTwo, ReadingMode::Accumulate, 4, 4002);
    assert(row.sample == 18 && row.average == 13);
    resetRow(row, true, 4500);
    assert(row.sample == 18 && row.average == 13 && !row.visable && row.timeTick == 14500);
    applyReading(row, 1, 2, scaleThree, ReadingMode::Accumulate, 2, 14501);
    assert(row.sample == 24 && row.average == 19);
    resetRow(row, false, 15000);
    applyReading(row, 1, 2, scaleThree, ReadingMode::Accumulate, 2, 25001);
    assert(row.sample == 6 && row.average == 6);
    // A constant would be rain that never fell, once for each read. Only the factor counts.
    const float whole[3] = {7, 0.5f, 9};
    resetRow(row, false, 30000);
    applyReading(row, 1, 2, whole, ReadingMode::Accumulate, 4, 40001);
    applyReading(row, 1, 2, whole, ReadingMode::Accumulate, 0, 41001);
    assert(row.sample == 2);
}

static void checkWarmGap()
{
    for (const uint32_t gap : {60000u, 60001u, 119000u})
    {
        SensorData rows[SENSOR_NUMBER]{};
        auto &row = rows[0];
        applyReading(row, 1, 60, identity, ReadingMode::Replace, 10, 70000);
        applyReading(row, 1, 60, identity, ReadingMode::Replace, 40, 81000);
        // The power coordinator and the waking worker both hide the rows.
        invalidateRows(rows);
        invalidateRows(rows);
        assert(!row.visable && row.timeSample == 81000);
        applyReading(row, 1, 60, identity, ReadingMode::Replace, 20, 81000 + gap);
        assert(row.visable && row.average == (gap > 60000 ? 20 : 30));
        assert(row.sum == 0 && row.counter == 0);
    }

    // A warm gap across millis() wrap expires a regular window but keeps rain.
    SensorData rows[SENSOR_NUMBER]{};
    for (auto mode : {ReadingMode::Replace, ReadingMode::Accumulate})
    {
        auto &row = rows[0];
        row = {};
        applyReading(row, 1, 60, identity, mode, 10, UINT32_MAX - 11000);
        applyReading(row, 1, 60, identity, mode, 40, UINT32_MAX - 1000);
        invalidateRows(rows);
        applyReading(row, 1, 60, identity, mode, 20, 59000);
        assert(row.average == (mode == ReadingMode::Replace ? 20 : 40));
        assert(row.sample == (mode == ReadingMode::Replace ? 20 : 70));
    }
}

// Samples from before a gap that is longer than the window are not in the average.
static void checkGap()
{
    for (const uint32_t late : {0u, 1u})
    {
        SensorData row{};
        applyReading(row, 10, 600, identity, ReadingMode::Replace, 4, 700000);
        assert(row.average == 4 && row.timeAvg == 700000);
        applyReading(row, 10, 600, identity, ReadingMode::Replace, 100, 710000);
        finishRead(row, 10, false, 720000);
        applyReading(row, 10, 600, identity, ReadingMode::Replace, 6, 1310000 + late);
        assert(row.sample == 6 && row.average == (late ? 6 : 53));
        assert(row.timeAvg == 1310000 + late && row.sum == 0 && row.counter == 0);
    }

    // A shorter gap leaves the samples of the window in it.
    SensorData row{};
    applyReading(row, 10, 600, identity, ReadingMode::Replace, 4, 700000);
    applyReading(row, 10, 600, identity, ReadingMode::Replace, 100, 710000);
    applyReading(row, 10, 600, identity, ReadingMode::Replace, 6, 800000);
    assert(row.average == 4 && row.sum == 106 && row.counter == 2);

    // The pulses of a gap are in the next sample, so rain keeps its sum.
    SensorData rain{};
    applyReading(rain, 10, 600, identity, ReadingMode::Accumulate, 1, 700000);
    applyReading(rain, 10, 600, identity, ReadingMode::Accumulate, 2, 710000);
    applyReading(rain, 10, 600, identity, ReadingMode::Accumulate, 6, 1400000);
    assert(rain.sample == 9 && rain.average == 5 && rain.sum == 0);
}

static void checkLongWindow()
{
    // A zero sample period can give a reading on every 100 ms worker scan.
    for (auto mode : {ReadingMode::Replace, ReadingMode::Accumulate})
    {
        SensorData row{};
        for (uint32_t i = 1; i <= 72000; ++i)
        {
            const uint32_t now = i * 100;
            assert(isDue(row, now));
            applyReading(row, 0, 7200, identity, mode, 20, now);
            assert(row.counter == i && row.sum == i * 20);
        }
        applyReading(row, 0, 7200, identity, mode, 20, 7200100);
        assert(row.average == 20 && row.timeAvg == 7200100);
        assert(row.sample == (mode == ReadingMode::Replace ? 20 : 72001 * 20));
        assert(row.counter == 0 && row.sum == 0);
    }
}

static void checkTimeWrap()
{
    SensorData row{};
    constexpr uint16_t maxRate = UINT16_MAX;
    constexpr uint32_t maxPeriod = uint32_t(maxRate) * 1000;
    applyReading(row, maxRate, maxRate, identity, ReadingMode::Replace, 2, maxPeriod);
    assert(row.timeTick == maxPeriod * 2 && row.timeAvg == 0 && row.counter == 1);
    applyReading(row, maxRate, maxRate, identity, ReadingMode::Replace, 4, maxPeriod + 1);
    assert(row.timeAvg == maxPeriod + 1 && row.average == 3);
    finishRead(row, maxRate, true, UINT32_MAX - 8);
    assert(row.timeTick == maxPeriod - 9);

    // Legacy unsigned elapsed wraps at 32 bits, including on a 64-bit host.
    row = {};
    row.timeAvg = UINT32_MAX - 499;
    applyReading(row, 1, 1, identity, ReadingMode::Replace, 5, 500);
    assert(row.counter == 1 && row.timeAvg == UINT32_MAX - 499);
    applyReading(row, 1, 1, identity, ReadingMode::Replace, 7, 501);
    assert(row.counter == 0 && row.average == 6 && row.timeAvg == 501);
    applyReading(row, 1, 1, identity, ReadingMode::Replace, 9, UINT32_MAX - 15);
    assert(row.timeTick == 984 && !isDue(row, UINT32_MAX - 14));
    // Due after the deadline, on either side of the wrap.
    assert(!isDue(row, 984) && isDue(row, 985));
    row.timeTick = UINT32_MAX - 1;
    assert(!isDue(row, UINT32_MAX - 1) && isDue(row, UINT32_MAX) && isDue(row, 1));
    finishRead(row, 1, false, UINT32_MAX);
    assert(row.timeTick == 29999);
    resetRow(row, true, UINT32_MAX);
    assert(row.timeTick == 9999 && row.sample == 9);
}

static void checkReset()
{
    SensorData rows[SENSOR_NUMBER];
    for (auto &row : rows)
        row = {11, 22, 33, 44, 55, 66, 77, 0, true};
    invalidateRows(rows);
    for (const auto &row : rows)
    {
        assert(!row.visable && row.timeSample == 55);
        assert(row.sample == 11 && row.average == 22 && row.sum == 33 && row.counter == 44);
        assert(row.timeAvg == 66 && row.timeTick == 77);
    }

    // Identity mask includes unrelated, reset, and preserved rows.
    for (auto &row : rows)
        row = {11, 22, 33, 44, 55, 66, 77, 0, true};
    resetChangedRows(rows, (1U << 0) | (1U << 9), (1U << 8) | (1U << 9), 5000);
    assert(!rows[0].visable && rows[0].sample == 0 && rows[0].average == 0);
    assert(!rows[9].visable && rows[9].sample == 11 && rows[9].average == 22);
    for (int i : {0, 9})
    {
        assert(rows[i].timeSample == 0 && rows[i].timeAvg == 0 && rows[i].timeTick == 15000);
        assert(rows[i].sum == 0 && rows[i].counter == 0);
    }
    for (int i = 1; i < 9; ++i)
    {
        assert(rows[i].visable && rows[i].sample == 11 && rows[i].average == 22);
        assert(rows[i].timeSample == 55 && rows[i].timeAvg == 66 && rows[i].timeTick == 77);
        assert(rows[i].sum == 33 && rows[i].counter == 44);
    }

    // Full initialization preserves readings but discards the average window.
    for (auto &row : rows)
    {
        row = {11, 22, 33, 44, 55, 66, 77, 0, true};
        resetRow(row, true, 6000);
        assert(!row.visable && row.sample == 11 && row.average == 22);
        assert(row.sum == 0 && row.counter == 0 && row.timeSample == 0);
        assert(row.timeAvg == 0 && row.timeTick == 16000);
    }
}

int main()
{
    static_assert(SENSOR_NUMBER == 10);
    static_assert(std::is_same_v<decltype(SensorData::counter), uint32_t>);
    static_assert(std::is_same_v<decltype(SensorData::timeSample), unsigned long>);
    static_assert(std::is_same_v<decltype(SensorData::timeAvg), unsigned long>);
    static_assert(std::is_same_v<decltype(SensorData::timeTick), unsigned long>);
    static_assert(std::is_same_v<decltype(SensorData::sample), double>);
    checkEquation();
    checkWarmGap();
    checkWindows();
    checkRain();
    checkGap();
    checkLongWindow();
    checkTimeWrap();
    checkReset();
    puts("Sensor row equations, windows, counters, clocks and resets passed");
}
