#include "core/features.h"
#include "core/table.h"
#include "settings/groups.h"
#include "config.h"
#include "weather/binding.h"
#include "intervals.h"
#include <array>
#include <cstring>

namespace fw::settings {
namespace {

constexpr size_t start = offsetof(Configuration, wx_en);
#define STATION_MEMBER(member) \
    StoreOf<decltype(Configuration::member)>::value, offsetof(Configuration, member) - start, sizeof(Configuration::member)

constexpr Field allStationFields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, STATION_MEMBER(wx_en)},
    {"callsign", nullptr, Kind::Text, 0, 0, Call | Drives, STATION_MEMBER(wx_mycall)},
    {"ssid", nullptr, Kind::Number, 0, 15, Whole | Ssid, STATION_MEMBER(wx_ssid)},
    {"object", nullptr, Kind::Text, 0, 0, 0, STATION_MEMBER(wx_object)},
    {"comment", nullptr, Kind::Text, 0, 0, 0, STATION_MEMBER(wx_comment)},
    {"path", nullptr, Kind::Number, 0, 16, Whole, STATION_MEMBER(wx_path)},
    // Zero would send without a pause.
    {"interval", "s", Kind::Number, shortest::weather, 65535, Whole, STATION_MEMBER(wx_interval)},
    {"timestamp", nullptr, Kind::Flag, 0, 1, Whole, STATION_MEMBER(wx_timestamp)},
    {"via_rf", nullptr, Kind::Flag, 0, 1, Whole, STATION_MEMBER(wx_2rf)},
    fw::table::from<Field>(fw::feature::rf2),
    {"via_rf2", nullptr, Kind::Flag, 0, 1, Whole, STATION_MEMBER(wx_2rf2)},
    fw::table::from<Field>(true),
    {"via_inet", nullptr, Kind::Flag, 0, 1, Whole, STATION_MEMBER(wx_2inet)},
    {"use_gnss", nullptr, Kind::Flag, 0, 1, Whole | Drives, STATION_MEMBER(wx_gps)},
    {"latitude", "\u00b0", Kind::Number, -90, 90, 0, STATION_MEMBER(wx_lat)},
    {"longitude", "\u00b0", Kind::Number, -180, 180, 0, STATION_MEMBER(wx_lon)},
    {"altitude", "m", Kind::Number, 0, 10000, 0, STATION_MEMBER(wx_alt)},
};
constexpr auto stationFields = fw::table::kept<allStationFields>();
#undef STATION_MEMBER
constexpr uint8_t stationCount = sizeof(stationFields) / sizeof(stationFields[0]);
constexpr size_t stationSize = offsetof(Configuration, wx_comment) + sizeof(Configuration::wx_comment) - start;
static_assert(stationSize <= maxDraft);

void narrowStation(unsigned index, const void *draft, Limits &limits)
{
    // The fixed position comes last.
    if (index >= stationCount - 3u)
        limits.active = !static_cast<const char *>(draft)[offsetof(Configuration, wx_gps) - start];
}

// Three settings make one choice: 0 is off, 3 the newest value of sensor 3 and
// 1003 its average.
constexpr uint16_t average = 1000;
using Sources = uint16_t[fw::wx::fieldCount];
static_assert(fw::wx::fieldCount == WX_SENSOR_NUM && sizeof(Sources) <= maxDraft);

constexpr const char *sourceKeys[] = {
    "wind_dir", "wind_speed", "wind_gust", "temperature", "rain", "rain_24h", "rain_midnight", "humidity", "pressure",
    "luminosity", "snow", "soil_temp", "soil_moisture", "water_temp", "water_tds", "water_level", "pm25", "pm10",
    "co2", "ch2o", "tvoc", "uv", "sound", "battery_volt", "battery_current", "solar_volt"};
static_assert(sizeof(sourceKeys) / sizeof(sourceKeys[0]) == fw::wx::fieldCount && fw::wx::fieldCount <= maxFields);

constexpr auto sourceFields = [] {
    std::array<Field, fw::wx::fieldCount> fields{};
    for (unsigned i = 0; i < fields.size(); ++i)
        fields[i] = {sourceKeys[i], nullptr, Kind::Number, 0, 65535, Whole, Store::U16,
                     static_cast<uint16_t>(i * sizeof(uint16_t)), sizeof(uint16_t)};
    return fields;
}();

constexpr auto sources = [] {
    std::array<Option, 1 + 2 * SENSOR_NUMBER> options{};
    for (unsigned i = 1; i <= SENSOR_NUMBER; ++i)
    {
        options[i].value = i;
        options[SENSOR_NUMBER + i].value = average + i;
    }
    return options;
}();

void narrowSource(unsigned, const void *, Limits &limits) { limits.options = {sources.data(), sources.size()}; }

uint16_t sourceOf(const Configuration &config, unsigned field)
{
    const uint8_t channel = config.wx_sensor_enable[field] ? config.wx_sensor_ch[field] : 0;
    return channel && config.wx_sensor_avg[field] ? average + channel : channel;
}

void readSources(const void *live, void *draft, unsigned)
{
    Sources &to = *static_cast<Sources *>(draft);
    for (unsigned i = 0; i < fw::wx::fieldCount; ++i)
        to[i] = sourceOf(*static_cast<const Configuration *>(live), i);
}

void writeSources(void *live, const void *draft, unsigned)
{
    auto &config = *static_cast<Configuration *>(live);
    const Sources &from = *static_cast<const Sources *>(draft);
    for (unsigned i = 0; i < fw::wx::fieldCount; ++i)
    {
        // An untouched field keeps the sensor it had before it was turned off.
        if (from[i] == sourceOf(config, i))
            continue;
        config.wx_sensor_enable[i] = from[i] != 0;
        if (!from[i])
            continue;
        config.wx_sensor_avg[i] = from[i] > average;
        config.wx_sensor_ch[i] = from[i] % average;
    }
}

} // namespace

extern const Group weatherGroup{stationFields.data(), stationCount, stationSize, narrowStation};
extern const Group weatherSourcesGroup{sourceFields.data(), sourceFields.size(), sizeof(Sources), narrowSource,
                                       readSources, writeSources};

} // namespace fw::settings
