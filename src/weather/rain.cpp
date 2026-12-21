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

    const uint32_t now = static_cast<uint32_t>(input.seconds);
    while (history.count > 0 &&
           uint32_t(now - input.entries[history.head].timestamp) >= 86400u)
        removeOldest(history, input.entries);
    if (history.count >= rainCapacity)
        removeOldest(history, input.entries);

    const size_t index = (history.head + history.count) % rainCapacity;
    input.entries[index] = {now, delta};
    history.total += delta;
    ++history.count;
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
