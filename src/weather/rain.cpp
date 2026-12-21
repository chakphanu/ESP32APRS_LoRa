#include "core.h"

namespace fw::wx {
namespace {

void removeOldest(History &history, RainEntry *entries)
{
    RainEntry &oldest = entries[history.head];
    history.total -= oldest.amount;
    oldest = {};
    history.head = (history.head + 1) % rainCapacity;
    --history.count;
}

} // namespace

namespace detail {

void appendRain(History &history, RainEntry *entries, uint32_t now, float delta)
{
    // Unsigned ages also expire entries that are now in the future after a
    // clock rollback, as the legacy code did.
    while (history.count > 0 &&
           uint32_t(now - entries[history.head].timestamp) >= 86400u)
        removeOldest(history, entries);
    if (history.count >= rainCapacity)
        removeOldest(history, entries);

    const size_t index = (history.head + history.count) % rainCapacity;
    entries[index] = {now, delta};
    history.total += delta;
    ++history.count;
}

void advanceRain(History &history, Summary &summary, uint8_t channel, bool visible,
                 float value, uint32_t epoch, const Cycle &cycle)
{
    float rain = history.lastRain;
    float delta = 0.0F;
    if (visible)
    {
        // The first source after a fresh history counts from zero, as the
        // legacy code did. A later change of source only sets the baseline.
        if (history.rainChannel != 0 &&
            (history.rainChannel != channel || history.rainEpoch != epoch))
            history.lastRain = value;
        history.rainChannel = channel;
        history.rainEpoch = epoch;

        rain = value;
        delta = rain - history.lastRain;
        // Legacy rule for a counter that restarted within the same source.
        if (delta < 0.0F)
            delta = rain;
    }

    // Without storage the delta is not recorded, as before.
    history.lastRain = rain;
    if (cycle.entries)
    {
        detail::appendRain(history, cycle.entries, static_cast<uint32_t>(cycle.seconds), delta);
        if (cycle.utcDay >= 0 && cycle.utcDay != history.midnightDay)
        {
            history.midnightTotal = 0.0F;
            history.midnightDay = cycle.utcDay;
        }
        history.midnightTotal += delta;
    }

    summary.rain = rain;
    summary.rain24hr = history.total;
    summary.rainMidnight = history.midnightTotal;
}

} // namespace detail

// Legacy path, kept byte-for-byte for adapter.cpp until Phase 2b.
void accumulate(WeatherData &data, History &history, float rain, const RainInput &input)
{
    if (input.interval > 0)
    {
        if (history.intervalStart == 0 ||
            (input.seconds >= history.intervalStart &&
             uint64_t(input.seconds) - uint64_t(history.intervalStart) >= input.interval))
        {
            data.rain = 0.0F;
            history.lastRain = 0.0F;
            history.intervalStart = input.seconds;
        }
    }

    float delta = rain - history.lastRain;
    if (delta < 0.0F)
        delta = rain;

    if (!input.entries)
    {
        // Preserve the snapshot when storage is unavailable.
        data.rain = rain;
        history.lastRain = rain;
        return;
    }

    detail::appendRain(history, input.entries, static_cast<uint32_t>(input.seconds), delta);
    data.rain24hr = history.total;

    if (input.utcDay >= 0 && input.utcDay != history.midnightDay)
    {
        data.rainmidnight = 0.0F;
        history.midnightDay = input.utcDay;
    }

    data.rain = rain;
    data.rainmidnight += delta;
    history.lastRain = rain;
}

} // namespace fw::wx
