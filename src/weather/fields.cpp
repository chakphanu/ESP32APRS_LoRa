#include "core.h"
#include "value.h"
#include "weather/logger.h"

namespace fw::wx {
namespace {

constexpr size_t gustIndex = 2;
constexpr size_t rainIndex = 4;
static_assert(WX_WIND_GUST == (uint32_t{1} << gustIndex) && WX_RAIN == (uint32_t{1} << rainIndex),
              "Gust and rain bindings moved");

// Calls use with the member that belongs to a flag.
template <class Data, class Use>
bool withField(Data &data, uint32_t flag, Use use)
{
    switch (flag)
    {
    case WX_WIND_DIR:       return use(data.winddirection);
    case WX_WIND_SPD:       return use(data.windspeed);
    case WX_WIND_GUST:      return use(data.windgust);
    case WX_TEMP:           return use(data.temperature);
    case WX_RAIN:           return use(data.rain);
    case WX_HUMIDITY:       return use(data.humidity);
    case WX_BARO:           return use(data.barometric);
    case WX_LUMINOSITY:     return use(data.solar);
    case WX_SNOW:           return use(data.snow);
    case WX_SOIL_TEMP:      return use(data.soil_temp);
    case WX_SOIL_MOISTURE:  return use(data.soil_moisture);
    case WX_WATER_TEMP:     return use(data.water_temp);
    case WX_WATER_TDS:      return use(data.water_tds);
    case WX_WATER_LEVEL:    return use(data.water_level);
    case WX_PM25:           return use(data.pm25);
    case WX_PM100:          return use(data.pm100);
    case WX_CO2:            return use(data.co2);
    case WX_CH2O:           return use(data.ch2o);
    case WX_TVOC:           return use(data.tvoc);
    case WX_UV:             return use(data.uv);
    case WX_SOUND:          return use(data.sound);
    case WX_VBAT:           return use(data.vbat);
    case WX_IBAT:           return use(data.ibat);
    case WX_VSOLAR:         return use(data.vsolar);
    default:              return false;
    }
}

bool assignField(WeatherData &data, uint32_t flag, double value)
{
    return withField(data, flag, [value](float &member) {
        member = detail::toFloat(value);
        return true;
    });
}

GustSource gustSource(const Plan &plan, const fw::sensor::Readings &input)
{
    const Binding field = plan.fields[gustIndex];
    const unsigned row = field.channel - 1u;
    return {field, row < SENSOR_NUMBER ? input.rows[row].sourceEpoch : 0};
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
    if (!readValue(input, field, raw))
        return false;
    value = detail::toFloat(raw);
    return true;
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

bool measuresRain(const Plan &plan)
{
    return plan.fields[rainIndex].channel != 0;
}

bool advance(History &history, Summary &summary, const Plan &plan,
             const fw::sensor::SensorSnapshot &input, const Cycle &cycle)
{
    if (cycle.id == 0 || cycle.id == history.cycle)
        return false;
    history.cycle = cycle.id;

    summary.gustSource = gustSource(plan, input.value);
    if (!(history.gustSource == summary.gustSource))
    {
        for (float &value : history.gust)
            value = 0;
        history.nextGust = 0;
        history.gustSource = summary.gustSource;
    }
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
    const bool live = report == Report::Live;
    const bool aprs = live || report == Report::Aprs;
    const bool matched = live ? summary.cycle != 0 && summary.inputsVersion == input.value.inputsVersion
                              : summary.matches(input);
    const bool gustMatches = matched && summary.gustSource == gustSource(plan, input.value);
    out = WeatherData{};
    if (matched)
    {
        // Values without visibility bits, as the legacy shared object held them.
        if (gustMatches)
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
        if (aprs && (flag == WX_WIND_GUST || (flag == WX_RAIN && !live)))
        {
            // The row decides visibility; the value comes from the cycle.
            if (flag == WX_WIND_GUST ? !gustMatches : !matched)
                visible = false;
            else if (visible)
                value = flag == WX_WIND_GUST ? summary.gust : summary.rain;
        }
        if (visible && assignField(out, flag, value))
            out.visable |= flag;
    }

    // The APRS view clamps its own humidity; shared state is never changed.
    if (aprs && out.humidity > 100.0F)
        out.humidity = 100.0F;
}

bool fieldValue(const WeatherData &data, uint32_t flag, float &value)
{
    return (data.visable & flag) && withField(data, flag, [&value](float member) {
        value = member;
        return true;
    });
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

} // namespace fw::wx
