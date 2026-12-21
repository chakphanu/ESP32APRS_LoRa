#include "core.h"
#include "value.h"
#include "weather/logger.h"

namespace fw::wx {
namespace {

constexpr size_t gustIndex = 2;
constexpr size_t rainIndex = 4;
static_assert(WX_WIND_GUST == (uint32_t{1} << gustIndex) && WX_RAIN == (uint32_t{1} << rainIndex),
              "Gust and rain bindings moved");

bool assignField(WeatherData &data, uint32_t flag, double value)
{
    switch (flag)
    {
    case WX_WIND_DIR:       return detail::assign(data.winddirection, value);
    case WX_WIND_SPD:       return detail::assign(data.windspeed, value);
    case WX_WIND_GUST:      return detail::assign(data.windgust, value);
    case WX_TEMP:           return detail::assign(data.temperature, value);
    case WX_RAIN:           return detail::assign(data.rain, value);
    case WX_HUMIDITY:       return detail::assign(data.humidity, value);
    case WX_BARO:           return detail::assign(data.barometric, value);
    case WX_LUMINOSITY:     return detail::assign(data.solar, value);
    case WX_SNOW:           return detail::assign(data.snow, value);
    case WX_SOIL_TEMP:      return detail::assign(data.soil_temp, value);
    case WX_SOIL_MOISTURE:  return detail::assign(data.soil_moisture, value);
    case WX_WATER_TEMP:     return detail::assign(data.water_temp, value);
    case WX_WATER_TDS:      return detail::assign(data.water_tds, value);
    case WX_WATER_LEVEL:    return detail::assign(data.water_level, value);
    case WX_PM25:           return detail::assign(data.pm25, value);
    case WX_PM100:          return detail::assign(data.pm100, value);
    case WX_CO2:            return detail::assign(data.co2, value);
    case WX_CH2O:           return detail::assign(data.ch2o, value);
    case WX_TVOC:           return detail::assign(data.tvoc, value);
    case WX_UV:             return detail::assign(data.uv, value);
    case WX_SOUND:          return detail::assign(data.sound, value);
    case WX_VBAT:           return detail::assign(data.vbat, value);
    case WX_IBAT:           return detail::assign(data.ibat, value);
    case WX_VSOLAR:         return detail::assign(data.vsolar, value);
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

// The single-row rule shared by advance() and project(): a float field read
// through the same binding, as the legacy APRS path assigned it.
bool readFloat(const fw::sensor::Readings &input, Binding field, float &value)
{
    double raw;
    return readValue(input, field, raw) && detail::assign(value, raw);
}

} // namespace

bool readValue(const fw::sensor::Readings &input, Binding field, double &value)
{
    if (field.channel == 0 || field.channel > SENSOR_NUMBER)
        return false;
    const unsigned row = field.channel - 1u;
    if (!input.valid(row))
        return false;
    const auto &observation = input.rows[row];
    value = field.average && input.hasAverage(row) ? observation.average : observation.sample;
    return true;
}

bool advance(History &history, Summary &summary, const Plan &plan,
             const fw::sensor::SensorSnapshot &input, const Cycle &cycle)
{
    if (cycle.id == 0 || cycle.id == history.cycle)
        return false;
    history.cycle = cycle.id;

    float gust = 0.0F;
    if (!readFloat(input.value, plan.fields[gustIndex], gust))
        gust = 0.0F;
    summary.gust = pushGust(history, gust);

    const Binding rainField = plan.fields[rainIndex];
    float rain = 0.0F;
    const bool rainVisible = readFloat(input.value, rainField, rain);
    const uint32_t epoch = rainVisible ? input.value.rows[rainField.channel - 1u].sourceEpoch : 0;
    detail::advanceRain(history, summary, rainField.channel, rainVisible, rain, epoch, cycle);

    summary.cycle = cycle.id;
    summary.revision = input.revision;
    summary.inputsVersion = input.value.inputsVersion;
    return true;
}

void project(WeatherData &out, const Summary &summary, const Plan &plan,
             const fw::sensor::SensorSnapshot &input, Report report)
{
    const bool aprs = report == Report::Aprs;
    const bool matched = summary.matches(input);
    out = WeatherData{};
    if (matched)
    {
        // Values without visibility bits, as the legacy shared object held them.
        out.windgust = summary.gust;
        out.rain = summary.rain;
        out.rain24hr = summary.rain24hr;
        out.rainmidnight = summary.rainMidnight;
    }

    size_t index = 0;
    for (uint32_t flag = WX_WIND_DIR; flag <= WX_VSOLAR; flag <<= 1, ++index)
    {
        // The derived rain fields have never been projected from sensor rows.
        if (flag == WX_RAIN24HR || flag == WX_RAIN_GMT || (!aprs && flag == WX_RAIN))
            continue;

        Binding field = plan.fields[index];
        if (!aprs)
            field.average = report == Report::JsonAverage;

        double value = 0.0;
        bool visible = readValue(input.value, field, value);
        if (aprs && (flag == WX_WIND_GUST || flag == WX_RAIN))
        {
            // The row decides visibility; the value comes from the cycle.
            if (!matched)
                visible = false;
            else if (visible)
                value = flag == WX_WIND_GUST ? summary.gust : summary.rain;
        }
        if (visible && assignField(out, flag, value))
            out.visable |= flag;
    }

    // The APRS view clamps its own humidity; shared state is never changed.
    if (aprs && out.humidity > 99.0F)
        out.humidity = 99.0F;
}

LogCell logValue(const fw::sensor::Readings &input, Binding field, uint16_t shortAverageRows,
                 double &value)
{
    if (field.channel == 0 || field.channel > SENSOR_NUMBER)
        return LogCell::Skip;
    const unsigned row = field.channel - 1u;
    value = 0.0;
    if (!input.valid(row))
        return LogCell::Invalid;
    const bool shortAverage = (shortAverageRows & (uint16_t{1} << row)) != 0;
    const auto &observation = input.rows[row];
    value = (field.average && shortAverage) || !input.hasAverage(row)
        ? observation.sample : observation.average;
    return LogCell::Value;
}

// ---------------------------------------------------------------------------
// Legacy path for adapter.cpp. Remove in Phase 2b.

namespace {

void recordGust(WeatherData &data, History &history, bool visible)
{
    data.windgust = pushGust(history, visible ? data.windgust : 0.0F);
}

} // namespace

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
    if (aprs && data.humidity > 99.0F)
        data.humidity = 99.0F;
}

} // namespace fw::wx
