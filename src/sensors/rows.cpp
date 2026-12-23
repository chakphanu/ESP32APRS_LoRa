#include "rows.h"

namespace fw::sensor {

namespace {

constexpr uint32_t initialDelayMs = 10000;
// A read is scheduled at most this far ahead: the longest sample period, with as much again for
// a scan that began before the row was scheduled.
constexpr uint32_t longestWaitMs = 2u * UINT16_MAX * 1000;

uint32_t periodMs(uint16_t seconds)
{
    return uint32_t(seconds) * 1000;
}

void invalidateRow(SensorData &row)
{
    row.visable = false;
    row.timeSample = 0;
}

} // namespace

double applyEquation(const float (&coefficients)[3], double raw)
{
    return coefficients[0] * raw * raw + coefficients[1] * raw + coefficients[2];
}

void applyReading(SensorData &row, uint16_t sampleSeconds, uint16_t averageSeconds,
                  const float (&coefficients)[3], ReadingMode mode, double raw,
                  uint32_t nowMs)
{
    // A sum over the reads takes only the factor: a constant would grow with every read.
    const double sample = mode == ReadingMode::Accumulate ? coefficients[1] * raw : applyEquation(coefficients, raw);
    // After a gap longer than the window, every sample in the sum is too old for
    // the average. Rain keeps its sum: the pulses of the gap are in this sample.
    if (mode == ReadingMode::Replace && row.visable &&
        nowMs - uint32_t(row.timeSample) > periodMs(averageSeconds))
    {
        row.sum = 0;
        row.counter = 0;
    }
    row.visable = true;
    row.missing = false;
    if (mode == ReadingMode::Accumulate)
        row.sample += sample;
    else
        row.sample = sample;
    row.sum += sample;
    ++row.counter;
    row.timeSample = nowMs;
    row.sampleSeconds = sampleSeconds;
    row.timeTick = nowMs + periodMs(sampleSeconds);
    if (nowMs - uint32_t(row.timeAvg) > periodMs(averageSeconds))
    {
        const double average = row.counter > 0 ? row.sum / row.counter : row.sum;
        if (mode == ReadingMode::Accumulate)
            row.average += average;
        else
            row.average = average;
        row.sum = 0;
        row.counter = 0;
        row.timeAvg = nowMs;
    }
}

bool isDue(const SensorData &row, uint32_t scanMs)
{
    // Due after the deadline, not at it. Anything further ahead than a schedule reaches is a
    // deadline that has passed, also on the other side of the wrap of millis().
    return uint32_t(row.timeTick) - scanMs > longestWaitMs;
}

void finishRead(SensorData &row, uint16_t sampleSeconds, bool success, uint32_t nowMs)
{
    row.timeTick = nowMs + (success ? periodMs(sampleSeconds) : readRetryMs);
    // The age wraps with millis() after 49.7 days, so a failed read keeps what it saw.
    if (!success && row.visable && sampleOverdue(nowMs - uint32_t(row.timeSample), row.sampleSeconds))
        row.missing = true;
}

void invalidateRows(SensorData (&rows)[SENSOR_NUMBER])
{
    for (auto &row : rows)
        invalidateRow(row);
}

void resetRow(SensorData &row, bool preserveMeasurement, uint32_t nowMs)
{
    if (!preserveMeasurement)
        row = {};
    else
    {
        invalidateRow(row);
        row.timeAvg = 0;
        row.sum = 0;
        row.counter = 0;
    }
    row.timeTick = nowMs + initialDelayMs;
}

void resetChangedRows(SensorData (&rows)[SENSOR_NUMBER], uint16_t identityMask,
                      uint16_t preserveRainMask, uint32_t nowMs)
{
    static_assert(SENSOR_NUMBER <= 16, "Row masks must cover every sensor");
    for (int i = 0; i < SENSOR_NUMBER; ++i)
    {
        const uint16_t bit = uint16_t(1) << i;
        if (identityMask & bit)
            resetRow(rows[i], (preserveRainMask & bit) != 0, nowMs);
    }
}

} // namespace fw::sensor
