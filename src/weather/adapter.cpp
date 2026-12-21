#include "weather.h"
#include "core.h"
#include "format.h"
#include "value.h"
#include "sensor.h"
#include "config.h"
#include "config_persistence.h"
#include <Arduino.h>
#include <stdlib.h>
#include <time.h>

// The APRS task owns the report state. Keep the legacy facade for callers.
WeatherData weather{};
float mslAltitude = 0.0F;

namespace {

using fw::wx::Binding;
using fw::wx::RainEntry;
using fw::wx::Report;

fw::wx::History history{};
static_assert(WX_VSOLAR == (1u << (WX_SENSOR_NUM - 1)), "Weather mapping size changed");

// The ring lives for the boot. Cold allocation can be retried after failure.
RainEntry *rainStorage()
{
    static RainEntry *entries = nullptr;
    if (entries)
        return entries;
#ifdef BOARD_HAS_PSRAM
    entries = static_cast<RainEntry *>(ps_calloc(fw::wx::rainCapacity, sizeof(RainEntry)));
#endif
    if (!entries)
        entries = static_cast<RainEntry *>(calloc(fw::wx::rainCapacity, sizeof(RainEntry)));
    return entries;
}

int dayKey(time_t now)
{
    struct tm utc;
    if (!gmtime_r(&now, &utc))
        return -1;
    return (utc.tm_year + 1900) * 1000 + utc.tm_yday;
}

Binding binding(size_t index, bool average)
{
    return {config.wx_sensor_enable[index] ? config.wx_sensor_ch[index] : uint8_t{0}, average};
}

uint16_t capture(Binding (&fields)[WX_SENSOR_NUM])
{
    // Preserve the persisted all-fields flag while capturing one routing table.
    // No settings lock is held across time conversion, allocation or formatting.
    fw::settings::Edit edit;
    for (size_t i = 0; i < WX_SENSOR_NUM; ++i)
        fields[i] = binding(i, config.wx_sensor_avg[i]);
    if (edit)
        config.wx_flage = UINT32_MAX;
    return config.wx_interval;
}

time_t collectReport(Report report)
{
    Binding fields[WX_SENSOR_NUM];
    const uint16_t interval = capture(fields);
    const time_t now = time(nullptr);
    fw::wx::RainInput rain{now, -1, interval, nullptr};
    if (report == Report::Aprs)
    {
        rain.entries = rainStorage();
        if (rain.entries)
            rain.utcDay = dayKey(now);
    }
    const fw::wx::Source source{fields, WX_SENSOR_NUM, sen, SENSOR_NUMBER};
    fw::wx::collect(weather, history, source, report, rain);
    return now;
}

// The original getSensor overloads also update the requested visibility bit.
template <class T>
void readField(uint32_t flag, T *out, int index, bool average)
{
    double value;
    if (out && index >= 0 && index < WX_SENSOR_NUM &&
        fw::wx::readValue(sen, SENSOR_NUMBER, binding(index, average), value) &&
        fw::wx::detail::assign(*out, value))
        weather.visable |= flag;
    else
        weather.visable &= ~flag;
}

} // namespace

void getSensor(uint32_t flag, float *out, int index, bool average)
{
    readField(flag, out, index, average);
}

void getSensor(uint32_t flag, uint16_t *out, int index, bool average)
{
    readField(flag, out, index, average);
}

void getSensor(uint32_t flag, uint32_t *out, int index, bool average)
{
    readField(flag, out, index, average);
}

int getRawWx(char *out, size_t capacity)
{
    if (!out || !capacity)
        return 0;
    collectReport(Report::Aprs);
    // Legacy t-field conversion differs between the two ESP32 architectures.
#ifdef __riscv
    constexpr auto negative = fw::wx::NegativeTemperature::ClampToZero;
#else
    constexpr auto negative = fw::wx::NegativeTemperature::WrapAsUnsigned;
#endif
    return static_cast<int>(fw::wx::formatAprs(weather, mslAltitude, out, capacity, negative));
}

int getRawWx(char *out)
{
    return getRawWx(out, 300);
}

int getWxJson(char *out, size_t capacity, bool average)
{
    if (!out || !capacity)
        return 0;
    const time_t now = collectReport(average ? Report::JsonAverage : Report::JsonSample);
    return static_cast<int>(fw::wx::formatJson(weather, mslAltitude, now, out, capacity));
}

int getWxJson(char *out, bool average)
{
    return getWxJson(out, 500, average);
}
