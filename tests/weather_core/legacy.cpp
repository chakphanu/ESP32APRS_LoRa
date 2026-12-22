// Reference copy of the pre-Phase-2b collect()/accumulate() path, used only to
// pin byte identity of the snapshot path. Do not use in firmware. Every helper
// below is a private copy of the production code at commit fb00571.

#include "legacy.h"

#include <limits>

namespace fw::wx::legacy {
namespace {

// --- Copy of src/weather/value.h ---------------------------------------------

inline bool assign(float &out, double value)
{
    // Preserve non-finite values for the report's field-specific formatting.
    constexpr float maximum = std::numeric_limits<float>::max();
    if (value > maximum)
        out = std::numeric_limits<float>::infinity();
    else if (value < -maximum)
        out = -std::numeric_limits<float>::infinity();
    else
        out = static_cast<float>(value);
    return true;
}

template <typename UInt>
inline bool assign(UInt &out, double value)
{
    static_assert(std::numeric_limits<UInt>::is_integer &&
                  !std::numeric_limits<UInt>::is_signed &&
                  std::numeric_limits<UInt>::digits <= 32);
    // Floating-to-integer conversion truncates before checking the range.
    constexpr double limit = double(std::numeric_limits<UInt>::max()) + 1.0;
    if (!(value > -1.0 && value < limit))
        return false;
    out = static_cast<UInt>(value);
    return true;
}

inline bool assign(uint8_t &out, double value)
{
    // The old UV projection used a uint16_t store. Retain its low byte
    // without accessing the adjacent byte of WeatherData.
    uint16_t wide;
    if (!assign(wide, value))
        return false;
    out = static_cast<uint8_t>(wide);
    return true;
}

// --- Copy of src/weather/fields.cpp helpers -----------------------------------

bool assignField(WeatherData &data, uint32_t flag, double value)
{
    switch (flag)
    {
    case WX_WIND_DIR:       return assign(data.winddirection, value);
    case WX_WIND_SPD:       return assign(data.windspeed, value);
    case WX_WIND_GUST:      return assign(data.windgust, value);
    case WX_TEMP:           return assign(data.temperature, value);
    case WX_RAIN:           return assign(data.rain, value);
    case WX_HUMIDITY:       return assign(data.humidity, value);
    case WX_BARO:           return assign(data.barometric, value);
    case WX_LUMINOSITY:     return assign(data.solar, value);
    case WX_SNOW:           return assign(data.snow, value);
    case WX_SOIL_TEMP:      return assign(data.soil_temp, value);
    case WX_SOIL_MOISTURE:  return assign(data.soil_moisture, value);
    case WX_WATER_TEMP:     return assign(data.water_temp, value);
    case WX_WATER_TDS:      return assign(data.water_tds, value);
    case WX_WATER_LEVEL:    return assign(data.water_level, value);
    case WX_PM25:           return assign(data.pm25, value);
    case WX_PM100:          return assign(data.pm100, value);
    case WX_CO2:            return assign(data.co2, value);
    case WX_CH2O:           return assign(data.ch2o, value);
    case WX_TVOC:           return assign(data.tvoc, value);
    case WX_UV:             return assign(data.uv, value);
    case WX_SOUND:          return assign(data.sound, value);
    case WX_VBAT:           return assign(data.vbat, value);
    // Not as before: the sensors give A now, and the field is still in mA.
    case WX_IBAT:           return assign(data.ibat, value * 1000.0);
    case WX_VSOLAR:         return assign(data.vsolar, value);
    default:              return false;
    }
}

// Store one cycle's gust in the five-cycle ring and return the peak.
float pushGust(History &history, float speed)
{
    if (history.nextGust >= sizeof(history.gust) / sizeof(history.gust[0]))
        history.nextGust = 0;
    history.gust[history.nextGust++] = speed;
    float peak = 0.0F;
    for (float value : history.gust)
    {
        if (value > peak)
            peak = value;
    }
    return peak;
}

void recordGust(WeatherData &data, History &history, bool visible)
{
    data.windgust = pushGust(history, visible ? data.windgust : 0.0F);
}

// --- Copy of src/weather/rain.cpp helpers -------------------------------------

void removeOldest(History &history, RainEntry *entries)
{
    RainEntry &oldest = entries[history.head];
    history.total -= oldest.amount;
    oldest = {};
    history.head = (history.head + 1) % rainCapacity;
    --history.count;
}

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

} // namespace

// --- Legacy entry points ------------------------------------------------------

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

    appendRain(history, input.entries, static_cast<uint32_t>(input.seconds), delta);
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

void collect(WeatherData &data, History &history, const Source &source, Report report,
             const RainInput &rain)
{
    const bool aprs = report == Report::Aprs;
    data.visable = 0;
    size_t index = 0;
    for (uint32_t flag = WX_WIND_DIR; flag <= WX_VSOLAR; flag <<= 1, ++index)
    {
        // The derived rain fields have never been projected from sensor rows.
        if (flag == WX_RAIN24HR || flag == WX_RAIN_GMT || (!aprs && flag == WX_RAIN))
            continue;

        Binding field{};
        if (source.fields && index < source.fieldCount)
            field = source.fields[index];
        if (!aprs)
            field.average = report == Report::JsonAverage;

        double value = 0.0;
        bool visible = readValue(source.rows, source.rowCount, field, value);
        if (visible)
            visible = assignField(data, flag, value);

        if (aprs && flag == WX_WIND_GUST)
            recordGust(data, history, visible);
        if (aprs && flag == WX_RAIN)
            accumulate(data, history, data.rain, rain);

        if (visible)
            data.visable |= flag;
    }

    // APRS historically clamps the stored humidity even when the field is missing.
    if (aprs && data.humidity > 100.0F)
        data.humidity = 100.0F;
}

} // namespace fw::wx::legacy
