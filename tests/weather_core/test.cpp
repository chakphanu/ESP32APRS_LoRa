#include "core.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <type_traits>

using namespace fw::wx;

namespace {

constexpr size_t fieldCount = 26;
constexpr uint32_t nonDerived = ((uint32_t{1} << fieldCount) - 1) &
                                ~(WX_RAIN24HR | WX_RAIN_GMT);
constexpr uint32_t nonRain = nonDerived & ~WX_RAIN;

void readPolicy()
{
    SensorData rows[2]{};
    rows[0].visable = true;
    rows[0].sample = -4.25;
    rows[0].average = 9.75;

    double value = 17.5;
    assert(!readValue(rows, 2, {0, true}, value));
    assert(!readValue(rows, 2, {3, false}, value));
    assert(!readValue(rows, 2, {2, false}, value));
    assert(!readValue(nullptr, 2, {1, true}, value));
    assert(value == 17.5);
    assert(readValue(rows, 2, {1, true}, value) && value == -4.25);
    rows[0].timeAvg = 1;
    assert(readValue(rows, 2, {1, false}, value) && value == -4.25);
    assert(readValue(rows, 2, {1, true}, value) && value == 9.75);
}

void everyFlag()
{
    for (size_t index = 0; index < fieldCount; ++index)
    {
        Binding bindings[fieldCount]{};
        SensorData row{};
        row.visable = true;
        row.sample = 7.75;
        row.average = 19.25;
        row.timeAvg = 1;
        bindings[index] = {1, true};
        const Source source{bindings, fieldCount, &row, 1};
        const RainInput rain{1000, 2026000, 3600, nullptr};
        const uint32_t flag = uint32_t{1} << index;

        for (Report report : {Report::Aprs, Report::JsonSample, Report::JsonAverage})
        {
            WeatherData data{};
            History history{};
            data.visable = ~uint32_t{0};
            collect(data, history, source, report, rain);
            const uint32_t expectedMask = report == Report::Aprs ? nonDerived : nonRain;
            assert(data.visable == (expectedMask & flag));
            // APRS advances history even if gust and rain have no visible row.
            assert(history.nextGust == (report == Report::Aprs ? 1 : 0));
        }
    }
}

struct ProjectionFixture
{
    Binding bindings[fieldCount]{};
    SensorData rows[fieldCount]{};
    RainEntry entries[rainCapacity]{};

    ProjectionFixture()
    {
        for (size_t index = 0; index < fieldCount; ++index)
        {
            bindings[index] = {static_cast<uint8_t>(index + 1), false};
            rows[index].visable = true;
            rows[index].sample = double(index) + 10.75;
            rows[index].average = double(index) + 20.5;
            rows[index].timeAvg = 1;
        }
        rows[7].sample = 100.0;
        rows[7].average = 60.25;
        rows[18].sample = 123456.75;
        rows[18].average = 987654.5;
        rows[21].sample = 0x1234 + 0.75;
        rows[21].average = 0x1425 + 0.5;
    }

    Source source() const
    {
        return {bindings, fieldCount, rows, fieldCount};
    }

    RainInput rain()
    {
        return {1000, 2026000, 3600, entries};
    }
};

void projectedValues(const WeatherData &data, bool average, bool aprs)
{
    const int integerBase = average ? 20 : 10;
    const float floatBase = average ? 20.5F : 10.75F;
    assert(data.visable == (aprs ? nonDerived : nonRain));
    assert(data.winddirection == integerBase);
    assert(data.windspeed == floatBase + 1);
    assert(data.windgust == floatBase + 2);
    assert(data.temperature == floatBase + 3);
    assert(data.humidity == (average ? 60.25F : aprs ? 99.0F : 100.0F));
    assert(data.barometric == floatBase + 8);
    assert(data.solar == integerBase + 9);
    assert(data.snow == integerBase + 10);
    assert(data.soil_temp == floatBase + 11);
    assert(data.soil_moisture == floatBase + 12);
    assert(data.water_temp == floatBase + 13);
    assert(data.water_tds == integerBase + 14);
    assert(data.water_level == integerBase + 15);
    assert(data.pm25 == integerBase + 16);
    assert(data.pm100 == integerBase + 17);
    assert(data.co2 == (average ? 987654u : 123456u));
    assert(data.ch2o == integerBase + 19);
    assert(data.tvoc == integerBase + 20);
    assert(data.uv == (average ? 0x25 : 0x34));
    assert(data.sound == floatBase + 22);
    assert(data.vbat == floatBase + 23);
    assert(data.ibat == floatBase + 24);
    assert(data.vsolar == floatBase + 25);
    assert(data.pbat == 73);
    assert(data.timeStamp == 42);
}

void allProjectedValues()
{
    ProjectionFixture fixture;
    WeatherData data{};
    History history{};
    data.pbat = 73;
    data.timeStamp = 42;
    collect(data, history, fixture.source(), Report::Aprs, fixture.rain());
    projectedValues(data, false, true);
    assert(data.rain == 14.75F);
    assert(data.rain24hr == 14.75F);
    assert(data.rainmidnight == 14.75F);

    // JSON ignores per-field average policy and does not advance history.
    collect(data, history, fixture.source(), Report::JsonAverage, fixture.rain());
    projectedValues(data, true, false);
    assert(history.nextGust == 1);
    assert(history.count == 1);
    assert(history.lastRain == 14.75F);
    assert(data.rain == 14.75F);
    assert(data.rain24hr == 14.75F);
    assert(data.rainmidnight == 14.75F);

    for (Binding &field : fixture.bindings)
        field.average = true;
    collect(data, history, fixture.source(), Report::JsonSample, fixture.rain());
    projectedValues(data, false, false);

    collect(data, history, fixture.source(), Report::Aprs, fixture.rain());
    projectedValues(data, true, true);
    assert(data.rain == 24.5F);
    assert(data.rain24hr == 24.5F);
    assert(history.count == 2);
    assert(history.nextGust == 2);

    // Unavailable average falls back to a sample despite the APRS binding.
    fixture.rows[3].timeAvg = 0;
    collect(data, history, fixture.source(), Report::Aprs, fixture.rain());
    assert(data.temperature == 13.75F);
    collect(data, history, fixture.source(), Report::JsonAverage, fixture.rain());
    assert(data.temperature == 13.75F);
}

void partialSourcesAndGust()
{
    Binding bindings[3]{};
    SensorData rows[2]{};
    rows[0].visable = true;
    rows[0].sample = 99;
    rows[1].visable = true;
    rows[1].sample = 30;
    bindings[0] = {3, false};
    bindings[1] = {1, false};
    bindings[2] = {2, false};
    Source source{bindings, 3, rows, 2};

    WeatherData data{};
    History history{};
    RainInput rain{1000, 2026000, 0, nullptr};
    data.winddirection = 77;
    data.humidity = 85.0F;
    collect(data, history, source, Report::Aprs, rain);
    assert(data.visable == (WX_WIND_SPD | WX_WIND_GUST));
    assert(data.winddirection == 77);
    assert(data.humidity == 85.0F);
    assert(data.windgust == 30.0F);

    rows[1].sample = 2;
    collect(data, history, source, Report::JsonSample, rain);
    assert(data.windgust == 2);
    assert(history.nextGust == 1);
    assert(history.gust[0] == 30);

    rows[1].visable = false;
    for (size_t i = 0; i < 4; ++i)
    {
        collect(data, history, source, Report::Aprs, rain);
        assert(data.visable == WX_WIND_SPD);
        assert(data.windgust == 30.0F);
    }
    assert(history.nextGust == 5);
    collect(data, history, source, Report::Aprs, rain);
    assert(data.windgust == 0);
    assert(history.nextGust == 1);

    rows[1].visable = true;
    rows[1].sample = -5;
    collect(data, history, source, Report::Aprs, rain);
    assert(data.visable == (WX_WIND_SPD | WX_WIND_GUST));
    assert(data.windgust == 0);

    // Missing humidity is still clamped on a raw report, as before.
    data.humidity = 100.0F;
    source.fieldCount = 0;
    collect(data, history, source, Report::Aprs, rain);
    assert(data.visable == 0 && data.humidity == 99.0F);
    source.fields = nullptr;
    source.fieldCount = fieldCount;
    collect(data, history, source, Report::JsonAverage, rain);
    assert(data.visable == 0);
}

void conversions()
{
    static_assert(std::is_same_v<decltype(WeatherData::uv), uint8_t>);
    Binding bindings[fieldCount]{};
    SensorData row{};
    row.visable = true;
    bindings[0] = bindings[18] = bindings[21] = {1, false};
    const Source source{bindings, fieldCount, &row, 1};
    WeatherData data{};
    History history{};
    const RainInput rain{0, -1, 0, nullptr};

    row.sample = 65535.9;
    collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_WIND_DIR | WX_CO2 | WX_UV));
    assert(data.winddirection == 65535 && data.co2 == 65535 && data.uv == 255);

    row.sample = -0.9;
    collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_WIND_DIR | WX_CO2 | WX_UV));
    assert(data.winddirection == 0 && data.co2 == 0 && data.uv == 0);

    row.sample = 4294967295.9;
    collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == WX_CO2);
    assert(data.co2 == UINT32_MAX && data.winddirection == 0 && data.uv == 0);

    for (double invalid : {-1.0, 4294967296.0, std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()})
    {
        row.sample = invalid;
        collect(data, history, source, Report::JsonSample, rain);
        assert(data.visable == 0 && data.co2 == UINT32_MAX);
    }

    bindings[23] = bindings[24] = bindings[25] = {1, false};
    row.sample = std::numeric_limits<double>::quiet_NaN();
    collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_VBAT | WX_IBAT | WX_VSOLAR));
    assert(std::isnan(data.vbat) && std::isnan(data.ibat) && std::isnan(data.vsolar));
    row.sample = -std::numeric_limits<double>::max();
    collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_VBAT | WX_IBAT | WX_VSOLAR));
    assert(std::isinf(data.vbat) && data.vbat < 0);
}

void rainDayAndInterval()
{
    WeatherData data{};
    History history{};
    RainEntry entries[rainCapacity]{};

    const int64_t start = 1700006400 - 120;
    const int day = 2023317;
    accumulate(data, history, 2, {start, day, 100, entries});
    assert(data.rain == 2 && data.rain24hr == 2 && data.rainmidnight == 2);
    accumulate(data, history, 5, {start + 80, day, 100, entries});
    assert(data.rain == 5 && data.rain24hr == 5 && data.rainmidnight == 5);
    accumulate(data, history, 5, {start + 100, day, 100, entries});
    assert(data.rain == 5 && data.rain24hr == 10 && data.rainmidnight == 10);
    accumulate(data, history, 8, {start + 120, day + 1, 100, entries});
    assert(data.rain == 8 && data.rain24hr == 13 && data.rainmidnight == 3);
    accumulate(data, history, 1, {start + 150, day + 1, 100, entries});
    assert(data.rain == 1 && data.rain24hr == 14 && data.rainmidnight == 4);
    accumulate(data, history, 1, {start + 86400 + 150, day + 2, 100, entries});
    assert(data.rain == 1 && data.rain24hr == 1 && data.rainmidnight == 1);
    assert(history.count == 1 && history.head == 5);

    // Invalid calendar conversion leaves the current midnight key unchanged.
    accumulate(data, history, 2, {start + 86400 + 151, -1, 100, entries});
    assert(data.rainmidnight == 2 && history.midnightDay == day + 2);
}

void rainWithoutStorageAndMissingRow()
{
    WeatherData data{};
    History history{};
    RainEntry entries[rainCapacity]{};
    data.rain24hr = 10;
    data.rainmidnight = 20;
    accumulate(data, history, 2, {1000, 2026000, 0, nullptr});
    accumulate(data, history, 3, {1001, 2026000, 0, nullptr});
    assert(data.rain == 3 && data.rain24hr == 10 && data.rainmidnight == 20);
    assert(history.count == 0 && history.midnightDay == -1 && history.lastRain == 3);
    accumulate(data, history, 4, {1002, 2026000, 0, entries});
    assert(data.rain24hr == 1 && data.rainmidnight == 1);
    assert(history.count == 1 && history.lastRain == 4);

    // A missing APRS rain row still accumulates the last stored rain value.
    const Source source{nullptr, 0, nullptr, 0};
    collect(data, history, source, Report::Aprs, {1003, 2026000, 0, entries});
    assert(data.visable == 0 && data.rain == 4 && data.rain24hr == 1);
    assert(history.count == 2 && history.lastRain == 4);
    collect(data, history, source, Report::Aprs, {1004, 2026000, 1, entries});
    assert(data.visable == 0 && data.rain == 4 && data.rain24hr == 5);
    assert(history.count == 3 && history.lastRain == 4);
    collect(data, history, source, Report::JsonAverage, {1005, 2026001, 1, entries});
    assert(data.visable == 0 && data.rain == 4 && data.rain24hr == 5);
    assert(history.count == 3 && history.midnightDay == 2026000);
}

void rainCapacityAndWrap()
{
    WeatherData data{};
    History history{};
    RainEntry entries[rainCapacity]{};
    const int64_t start = 100000;
    for (size_t index = 0; index < rainCapacity + 3; ++index)
    {
        accumulate(data, history, float(index + 1) / 4, {start + int64_t(index) * 30, 1, 0, entries});
        assert(history.count <= rainCapacity);
    }
    assert(history.count == rainCapacity && history.head == 3);
    assert(data.rain24hr == 360.0F);
    // Exactly 86400 seconds old expires; younger entries are retained.
    accumulate(data, history, 360.75F, {start + 90 + 86400, 2, 0, entries});
    assert(history.count == rainCapacity && history.head == 4 && data.rain24hr == 359.75F);
    accumulate(data, history, 361, {start + 90 + 86400 + 43200, 3, 0, entries});
    assert(history.count == 2 && data.rain24hr == 0.25F);

    History wrapped{};
    WeatherData other{};
    RainEntry wrapEntries[rainCapacity]{};
    const int64_t nearWrap = int64_t{UINT32_MAX} - 30;
    accumulate(other, wrapped, 2, {nearWrap, 1, 0, wrapEntries});
    accumulate(other, wrapped, 5, {nearWrap + 60, 2, 0, wrapEntries});
    assert(other.rain24hr == 5 && wrapped.count == 2);
    accumulate(other, wrapped, 5, {nearWrap + 86400, 3, 0, wrapEntries});
    assert(other.rain24hr == 3 && wrapped.count == 2 && wrapped.head == 1);
    // The second independent instance cannot change the first.
    assert(history.count == 2 && data.rain24hr == 0.25F);
}

void rainClockRollback()
{
    WeatherData data{};
    History history{};
    RainEntry entries[rainCapacity]{};
    accumulate(data, history, 2, {1000, 5, 500, entries});
    accumulate(data, history, 5, {1100, 5, 500, entries});
    // Legacy unsigned timestamp expiry removes entries now in the future.
    accumulate(data, history, 6, {950, 4, 500, entries});
    assert(history.intervalStart == 1000);
    assert(history.count == 1 && history.head == 2);
    assert(data.rain24hr == 1 && data.rainmidnight == 1);
    accumulate(data, history, 6, {1500, 5, 500, entries});
    assert(history.intervalStart == 1500);
    assert(data.rain24hr == 7 && data.rainmidnight == 6);
}

} // namespace

int main()
{
    readPolicy();
    everyFlag();
    allProjectedValues();
    partialSourcesAndGust();
    conversions();
    rainDayAndInterval();
    rainWithoutStorageAndMissingRow();
    rainCapacityAndWrap();
    rainClockRollback();
    std::puts("weather core OK");
}
