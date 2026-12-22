#include "core.h"
#include "format.h"
#include "legacy.h"
#include "weather/logger.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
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
    assert(!legacy::readValue(rows, 2, {0, true}, value));
    assert(!legacy::readValue(rows, 2, {3, false}, value));
    assert(!legacy::readValue(rows, 2, {2, false}, value));
    assert(!legacy::readValue(nullptr, 2, {1, true}, value));
    assert(value == 17.5);
    assert(legacy::readValue(rows, 2, {1, true}, value) && value == -4.25);
    rows[0].timeAvg = 1;
    assert(legacy::readValue(rows, 2, {1, false}, value) && value == -4.25);
    assert(legacy::readValue(rows, 2, {1, true}, value) && value == 9.75);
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
        const legacy::Source source{bindings, fieldCount, &row, 1};
        const legacy::RainInput rain{1000, 2026000, 3600, nullptr};
        const uint32_t flag = uint32_t{1} << index;

        for (Report report : {Report::Aprs, Report::JsonSample, Report::JsonAverage})
        {
            WeatherData data{};
            legacy::History history{};
            data.visable = ~uint32_t{0};
            legacy::collect(data, history, source, report, rain);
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

    legacy::Source source() const
    {
        return {bindings, fieldCount, rows, fieldCount};
    }

    legacy::RainInput rain()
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
    legacy::History history{};
    data.pbat = 73;
    data.timeStamp = 42;
    legacy::collect(data, history, fixture.source(), Report::Aprs, fixture.rain());
    projectedValues(data, false, true);
    assert(data.rain == 14.75F);
    assert(data.rain24hr == 14.75F);
    assert(data.rainmidnight == 14.75F);

    // JSON ignores per-field average policy and does not advance history.
    legacy::collect(data, history, fixture.source(), Report::JsonAverage, fixture.rain());
    projectedValues(data, true, false);
    assert(history.nextGust == 1);
    assert(history.count == 1);
    assert(history.lastRain == 14.75F);
    assert(data.rain == 14.75F);
    assert(data.rain24hr == 14.75F);
    assert(data.rainmidnight == 14.75F);

    for (Binding &field : fixture.bindings)
        field.average = true;
    legacy::collect(data, history, fixture.source(), Report::JsonSample, fixture.rain());
    projectedValues(data, false, false);

    legacy::collect(data, history, fixture.source(), Report::Aprs, fixture.rain());
    projectedValues(data, true, true);
    assert(data.rain == 24.5F);
    assert(data.rain24hr == 24.5F);
    assert(history.count == 2);
    assert(history.nextGust == 2);

    // Unavailable average falls back to a sample despite the APRS binding.
    fixture.rows[3].timeAvg = 0;
    legacy::collect(data, history, fixture.source(), Report::Aprs, fixture.rain());
    assert(data.temperature == 13.75F);
    legacy::collect(data, history, fixture.source(), Report::JsonAverage, fixture.rain());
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
    legacy::Source source{bindings, 3, rows, 2};

    WeatherData data{};
    legacy::History history{};
    legacy::RainInput rain{1000, 2026000, 0, nullptr};
    data.winddirection = 77;
    data.humidity = 85.0F;
    legacy::collect(data, history, source, Report::Aprs, rain);
    assert(data.visable == (WX_WIND_SPD | WX_WIND_GUST));
    assert(data.winddirection == 77);
    assert(data.humidity == 85.0F);
    assert(data.windgust == 30.0F);

    rows[1].sample = 2;
    legacy::collect(data, history, source, Report::JsonSample, rain);
    assert(data.windgust == 2);
    assert(history.nextGust == 1);
    assert(history.gust[0] == 30);

    rows[1].visable = false;
    for (size_t i = 0; i < 4; ++i)
    {
        legacy::collect(data, history, source, Report::Aprs, rain);
        assert(data.visable == WX_WIND_SPD);
        assert(data.windgust == 30.0F);
    }
    assert(history.nextGust == 5);
    legacy::collect(data, history, source, Report::Aprs, rain);
    assert(data.windgust == 0);
    assert(history.nextGust == 1);

    rows[1].visable = true;
    rows[1].sample = -5;
    legacy::collect(data, history, source, Report::Aprs, rain);
    assert(data.visable == (WX_WIND_SPD | WX_WIND_GUST));
    assert(data.windgust == 0);

    // Missing humidity is still clamped on a raw report, as before.
    data.humidity = 100.0F;
    source.fieldCount = 0;
    legacy::collect(data, history, source, Report::Aprs, rain);
    assert(data.visable == 0 && data.humidity == 99.0F);
    source.fields = nullptr;
    source.fieldCount = fieldCount;
    legacy::collect(data, history, source, Report::JsonAverage, rain);
    assert(data.visable == 0);
}

void conversions()
{
    static_assert(std::is_same_v<decltype(WeatherData::uv), uint8_t>);
    Binding bindings[fieldCount]{};
    SensorData row{};
    row.visable = true;
    bindings[0] = bindings[18] = bindings[21] = {1, false};
    const legacy::Source source{bindings, fieldCount, &row, 1};
    WeatherData data{};
    legacy::History history{};
    const legacy::RainInput rain{0, -1, 0, nullptr};

    row.sample = 65535.9;
    legacy::collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_WIND_DIR | WX_CO2 | WX_UV));
    assert(data.winddirection == 65535 && data.co2 == 65535 && data.uv == 255);

    row.sample = -0.9;
    legacy::collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_WIND_DIR | WX_CO2 | WX_UV));
    assert(data.winddirection == 0 && data.co2 == 0 && data.uv == 0);

    row.sample = 4294967295.9;
    legacy::collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == WX_CO2);
    assert(data.co2 == UINT32_MAX && data.winddirection == 0 && data.uv == 0);

    for (double invalid : {-1.0, 4294967296.0, std::numeric_limits<double>::infinity(),
                           std::numeric_limits<double>::quiet_NaN()})
    {
        row.sample = invalid;
        legacy::collect(data, history, source, Report::JsonSample, rain);
        assert(data.visable == 0 && data.co2 == UINT32_MAX);
    }

    bindings[23] = bindings[24] = bindings[25] = {1, false};
    row.sample = std::numeric_limits<double>::quiet_NaN();
    legacy::collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_VBAT | WX_IBAT | WX_VSOLAR));
    assert(std::isnan(data.vbat) && std::isnan(data.ibat) && std::isnan(data.vsolar));
    row.sample = -std::numeric_limits<double>::max();
    legacy::collect(data, history, source, Report::JsonSample, rain);
    assert(data.visable == (WX_VBAT | WX_IBAT | WX_VSOLAR));
    assert(std::isinf(data.vbat) && data.vbat < 0);
}

void rainDayAndInterval()
{
    WeatherData data{};
    legacy::History history{};
    RainEntry entries[rainCapacity]{};

    const int64_t start = 1700006400 - 120;
    const int day = 2023317;
    legacy::accumulate(data, history, 2, {start, day, 100, entries});
    assert(data.rain == 2 && data.rain24hr == 2 && data.rainmidnight == 2);
    legacy::accumulate(data, history, 5, {start + 80, day, 100, entries});
    assert(data.rain == 5 && data.rain24hr == 5 && data.rainmidnight == 5);
    legacy::accumulate(data, history, 5, {start + 100, day, 100, entries});
    assert(data.rain == 5 && data.rain24hr == 10 && data.rainmidnight == 10);
    legacy::accumulate(data, history, 8, {start + 120, day + 1, 100, entries});
    assert(data.rain == 8 && data.rain24hr == 13 && data.rainmidnight == 3);
    legacy::accumulate(data, history, 1, {start + 150, day + 1, 100, entries});
    assert(data.rain == 1 && data.rain24hr == 14 && data.rainmidnight == 4);
    legacy::accumulate(data, history, 1, {start + 86400 + 150, day + 2, 100, entries});
    assert(data.rain == 1 && data.rain24hr == 1 && data.rainmidnight == 1);
    assert(history.count == 1 && history.head == 5);

    // Invalid calendar conversion leaves the current midnight key unchanged.
    legacy::accumulate(data, history, 2, {start + 86400 + 151, -1, 100, entries});
    assert(data.rainmidnight == 2 && history.midnightDay == day + 2);
}

void rainWithoutStorageAndMissingRow()
{
    WeatherData data{};
    legacy::History history{};
    RainEntry entries[rainCapacity]{};
    data.rain24hr = 10;
    data.rainmidnight = 20;
    legacy::accumulate(data, history, 2, {1000, 2026000, 0, nullptr});
    legacy::accumulate(data, history, 3, {1001, 2026000, 0, nullptr});
    assert(data.rain == 3 && data.rain24hr == 10 && data.rainmidnight == 20);
    assert(history.count == 0 && history.midnightDay == -1 && history.lastRain == 3);
    legacy::accumulate(data, history, 4, {1002, 2026000, 0, entries});
    assert(data.rain24hr == 1 && data.rainmidnight == 1);
    assert(history.count == 1 && history.lastRain == 4);

    // A missing APRS rain row still accumulates the last stored rain value.
    const legacy::Source source{nullptr, 0, nullptr, 0};
    legacy::collect(data, history, source, Report::Aprs, {1003, 2026000, 0, entries});
    assert(data.visable == 0 && data.rain == 4 && data.rain24hr == 1);
    assert(history.count == 2 && history.lastRain == 4);
    legacy::collect(data, history, source, Report::Aprs, {1004, 2026000, 1, entries});
    assert(data.visable == 0 && data.rain == 4 && data.rain24hr == 5);
    assert(history.count == 3 && history.lastRain == 4);
    legacy::collect(data, history, source, Report::JsonAverage, {1005, 2026001, 1, entries});
    assert(data.visable == 0 && data.rain == 4 && data.rain24hr == 5);
    assert(history.count == 3 && history.midnightDay == 2026000);
}

void rainCapacityAndWrap()
{
    WeatherData data{};
    legacy::History history{};
    RainEntry entries[rainCapacity]{};
    const int64_t start = 100000;
    for (size_t index = 0; index < rainCapacity + 3; ++index)
    {
        legacy::accumulate(data, history, float(index + 1) / 4, {start + int64_t(index) * 30, 1, 0, entries});
        assert(history.count <= rainCapacity);
    }
    assert(history.count == rainCapacity && history.head == 3);
    assert(data.rain24hr == 360.0F);
    // Exactly 86400 seconds old expires; younger entries are retained.
    legacy::accumulate(data, history, 360.75F, {start + 90 + 86400, 2, 0, entries});
    assert(history.count == rainCapacity && history.head == 4 && data.rain24hr == 359.75F);
    legacy::accumulate(data, history, 361, {start + 90 + 86400 + 43200, 3, 0, entries});
    assert(history.count == 2 && data.rain24hr == 0.25F);

    legacy::History wrapped{};
    WeatherData other{};
    RainEntry wrapEntries[rainCapacity]{};
    const int64_t nearWrap = int64_t{UINT32_MAX} - 30;
    legacy::accumulate(other, wrapped, 2, {nearWrap, 1, 0, wrapEntries});
    legacy::accumulate(other, wrapped, 5, {nearWrap + 60, 2, 0, wrapEntries});
    assert(other.rain24hr == 5 && wrapped.count == 2);
    legacy::accumulate(other, wrapped, 5, {nearWrap + 86400, 3, 0, wrapEntries});
    assert(other.rain24hr == 3 && wrapped.count == 2 && wrapped.head == 1);
    // The second independent instance cannot change the first.
    assert(history.count == 2 && data.rain24hr == 0.25F);
}

void rainClockRollback()
{
    WeatherData data{};
    legacy::History history{};
    RainEntry entries[rainCapacity]{};
    legacy::accumulate(data, history, 2, {1000, 5, 500, entries});
    legacy::accumulate(data, history, 5, {1100, 5, 500, entries});
    // Legacy unsigned timestamp expiry removes entries now in the future.
    legacy::accumulate(data, history, 6, {950, 4, 500, entries});
    assert(history.intervalStart == 1000);
    assert(history.count == 1 && history.head == 2);
    assert(data.rain24hr == 1 && data.rainmidnight == 1);
    legacy::accumulate(data, history, 6, {1500, 5, 500, entries});
    assert(history.intervalStart == 1500);
    assert(data.rain24hr == 7 && data.rainmidnight == 6);
}


// ---------------------------------------------------------------------------
// Snapshot path: advance() and project().

using fw::sensor::Readings;
using fw::sensor::SensorSnapshot;

// Producer mapping of a legacy row: visible = visable, averaged = timeAvg > 0.
// src/sensors/core.cpp sets the bit when timeAvg changes on a new average and
// src/sensors/snapshot.cpp clears it when the row identity is reset.
SensorSnapshot toSnapshot(const SensorData (&rows)[SENSOR_NUMBER], uint32_t revision,
                          uint32_t version = 1)
{
    SensorSnapshot out{};
    out.revision = revision;
    out.value.inputsVersion = version;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
    {
        auto &row = out.value.rows[i];
        row.sample = rows[i].sample;
        row.average = rows[i].average;
        row.sampledMs = uint32_t(rows[i].timeSample);
        row.averagedMs = uint32_t(rows[i].timeAvg);
        row.sourceEpoch = 1;
        if (rows[i].visable)
            out.value.visible |= uint16_t{1} << i;
        if (rows[i].timeAvg > 0)
            out.value.averaged |= uint16_t{1} << i;
    }
    return out;
}

Plan planFor(const Binding (&fields)[fieldCount])
{
    Plan plan;
    for (size_t i = 0; i < fieldCount; ++i)
        plan.fields[i] = fields[i];
    return plan;
}

bool sameHistory(const History &a, const History &b)
{
    return std::memcmp(a.gust, b.gust, sizeof(a.gust)) == 0 && a.nextGust == b.nextGust &&
           a.midnightDay == b.midnightDay &&
           a.head == b.head && a.count == b.count && a.total == b.total &&
           a.lastRain == b.lastRain && a.midnightTotal == b.midnightTotal &&
           a.rainEpoch == b.rainEpoch && a.rainChannel == b.rainChannel && a.cycle == b.cycle;
}

bool sameSummary(const Summary &a, const Summary &b)
{
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}

struct Rendered {
    char text[500];
    size_t length;
};

Rendered renderAprs(const WeatherData &data)
{
    Rendered out{};
    out.length = formatAprs(data, 12.5F, out.text, sizeof(out.text));
    return out;
}

Rendered renderJson(const WeatherData &data, int64_t seconds)
{
    Rendered out{};
    out.length = formatJson(data, 12.5F, seconds, out.text, sizeof(out.text));
    return out;
}

bool sameText(const Rendered &a, const Rendered &b)
{
    return a.length == b.length && std::memcmp(a.text, b.text, a.length) == 0;
}

// Every hasAverage/timeAvg case the producer can create gives the legacy value.
void snapshotReadEquivalence()
{
    for (int visible = 0; visible < 2; ++visible)
        for (unsigned long timeAvg : {0ul, 1ul, 77ul})
            for (int average = 0; average < 2; ++average)
                for (uint8_t channel : {uint8_t{0}, uint8_t{1}, uint8_t{2}, uint8_t{SENSOR_NUMBER},
                                        uint8_t{SENSOR_NUMBER + 1}, uint8_t{255}})
                {
                    SensorData rows[SENSOR_NUMBER]{};
                    for (auto &row : rows)
                    {
                        row.visable = visible;
                        row.sample = -4.25;
                        row.average = 9.75;
                        row.timeAvg = timeAvg;
                    }
                    const SensorSnapshot input = toSnapshot(rows, 1);
                    const Binding field{channel, average != 0};
                    double reference = 17.5, current = 17.5;
                    const bool legacyOk = legacy::readValue(rows, SENSOR_NUMBER, field, reference);
                    const bool currentOk = readValue(input.value, field, current);
                    assert(legacyOk == currentOk && reference == current);
                }

    // Not equivalent: an average stored at millis() == 0 has timeAvg == 0 but
    // the bit set. The snapshot rule uses the average; the legacy rule did not.
    Readings readings{};
    readings.visible = readings.averaged = 1;
    readings.rows[0] = {1.5, 2.5, 0, 0, 1, 1};
    double value = 0;
    assert(readValue(readings, {1, true}, value) && value == 2.5);
    assert(readValue(readings, {1, false}, value) && value == 1.5);
    // Validity is the visible bit; an average does not make a row valid.
    readings.visible = 0;
    assert(!readValue(readings, {1, true}, value) && value == 1.5);
}

struct Station {
    SensorData rows[SENSOR_NUMBER]{};
    Binding fields[fieldCount]{};
    RainEntry legacyEntries[rainCapacity]{};
    RainEntry entries[rainCapacity]{};

    Station()
    {
        // Ten rows shared by 26 fields; several fields read the same row.
        for (size_t i = 0; i < fieldCount; ++i)
            fields[i] = {uint8_t(i % SENSOR_NUMBER + 1), (i % 3) == 0};
        for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        {
            rows[i].visable = true;
            rows[i].sample = 10.25 + i;
            rows[i].average = 20.5 + i;
            rows[i].timeAvg = i % 2;
        }
    }
};

// For the same inputs, without interval resets or source changes, the
// snapshot path renders exactly the legacy bytes for every report.
void legacyByteIdentity()
{
    Station station;
    WeatherData shared{};
    legacy::History legacyHistory{};
    History history{};
    Summary summary{};
    const Plan plan = planFor(station.fields);

    for (uint32_t cycle = 1; cycle <= 40; ++cycle)
    {
        auto &rows = station.rows;
        rows[2].sample = double((cycle * 7) % 23);        // gust and humidity
        rows[2].visable = (cycle % 5) != 0;
        rows[4].sample += (cycle % 3) ? 0.25 : 0.0;        // rain counter
        rows[4].visable = (cycle % 7) != 0;
        rows[7].sample = 95.0 + double(cycle % 9);         // humidity above 99
        rows[8].sample = cycle % 4 ? 1013.25 : -3.0;       // UV and pressure
        rows[1].timeAvg = cycle % 6 ? 0 : 1000;
        const int64_t now = 1700000000 + int64_t(cycle) * 600;
        const int day = 2023000 + int(cycle / 10);
        const SensorSnapshot input = toSnapshot(rows, cycle);
        const legacy::Source source{station.fields, fieldCount, rows, SENSOR_NUMBER};

        legacy::collect(shared, legacyHistory, source, Report::Aprs, {now, day, 0, station.legacyEntries});
        const Rendered before = renderAprs(shared);
        assert(advance(history, summary, plan, input, {cycle, now, day, station.entries}));
        WeatherData view{};
        project(view, summary, plan, input, Report::Aprs);
        assert(sameText(before, renderAprs(view)));
        for (auto negative : {NegativeTemperature::ClampToZero, NegativeTemperature::WrapAsUnsigned})
        {
            Rendered a{}, b{};
            a.length = formatAprs(shared, 0, a.text, sizeof(a.text), negative);
            b.length = formatAprs(view, 0, b.text, sizeof(b.text), negative);
            assert(sameText(a, b));
        }
        assert(view.rain24hr == shared.rain24hr && view.rainmidnight == shared.rainmidnight);
        assert(view.windgust == shared.windgust && view.humidity == shared.humidity);

        for (Report report : {Report::JsonSample, Report::JsonAverage})
        {
            legacy::collect(shared, legacyHistory, source, report, {now, day, 0, nullptr});
            project(view, summary, plan, input, report);
            assert(sameText(renderJson(shared, now), renderJson(view, now)));
        }
    }
    assert(legacyHistory.count == history.count && legacyHistory.total == history.total);
}

void advanceOnceRenderTwice()
{
    Station station;
    History history{};
    Summary summary{};
    station.rows[7].sample = 100.0; // humidity, sample binding
    const Plan plan = planFor(station.fields);
    const SensorSnapshot input = toSnapshot(station.rows, 9);
    assert(advance(history, summary, plan, input, {5, 100000, 7, station.entries}));
    assert(history.nextGust == 1 && history.count == 1 && summary.cycle == 5);

    const History savedHistory = history;
    const Summary savedSummary = summary;
    WeatherData first{}, second{};
    project(first, summary, plan, input, Report::Aprs);
    for (Report report : {Report::JsonAverage, Report::JsonSample, Report::JsonAverage})
    {
        WeatherData json{};
        project(json, summary, plan, input, report);
    }
    project(second, summary, plan, input, Report::Aprs);
    assert(sameText(renderAprs(first), renderAprs(second)));
    assert(std::memcmp(&first, &second, sizeof(first)) == 0);
    assert(sameHistory(history, savedHistory) && sameSummary(summary, savedSummary));

    // A retried or repeated cycle id cannot advance the history again.
    assert(!advance(history, summary, plan, input, {5, 100600, 7, station.entries}));
    assert(!advance(history, summary, plan, input, {0, 100600, 7, station.entries}));
    assert(sameHistory(history, savedHistory) && sameSummary(summary, savedSummary));
    assert(advance(history, summary, plan, input, {6, 100600, 7, station.entries}));
    assert(history.nextGust == 2 && history.count == 2);

    // The APRS humidity clamp exists only in the APRS view.
    WeatherData json{};
    project(json, summary, plan, input, Report::JsonSample);
    project(first, summary, plan, input, Report::Aprs);
    assert(json.humidity == 100.0F && first.humidity == 99.0F);
    assert(input.value.rows[7].sample == 100.0);
}

void jsonAverageDoesNotAdvance()
{
    Station station;
    station.rows[2].sample = 30;   // gust row
    station.rows[4].sample = 2.5;  // rain row
    History history{};
    Summary summary{};
    const Plan plan = planFor(station.fields);
    SensorSnapshot input = toSnapshot(station.rows, 3);
    for (int i = 0; i < 8; ++i)
    {
        WeatherData view{};
        project(view, summary, plan, input, Report::JsonAverage);
        assert(!(view.visable & (WX_RAIN | WX_RAIN24HR | WX_RAIN_GMT)));
    }
    assert(sameHistory(history, History{}) && summary.cycle == 0);

    assert(advance(history, summary, plan, input, {1, 1000, 1, station.entries}));
    station.rows[4].sample = 9.0;
    input = toSnapshot(station.rows, 4);
    const History saved = history;
    for (int i = 0; i < 8; ++i)
    {
        WeatherData view{};
        project(view, summary, plan, input, Report::JsonAverage);
        project(view, summary, plan, input, Report::JsonSample);
    }
    assert(sameHistory(history, saved) && summary.rain24hr == 2.5F && history.nextGust == 1);
}

void invalidRowsAreAbsent()
{
    Station station;
    for (auto &row : station.rows)
        row.visable = false;
    station.rows[3].visable = true; // temperature row only
    History history{};
    Summary summary{};
    const Plan plan = planFor(station.fields);
    const SensorSnapshot input = toSnapshot(station.rows, 1);
    assert(advance(history, summary, plan, input, {1, 1000, 1, station.entries}));
    // Missing gust and rain rows still advance one cycle with nothing counted.
    assert(history.nextGust == 1 && history.count == 1 && history.total == 0);

    uint32_t fromRowFour = 0;
    for (size_t i = 0; i < fieldCount; ++i)
        if (station.fields[i].channel == 4)
            fromRowFour |= uint32_t{1} << i;
    for (Report report : {Report::Aprs, Report::JsonSample, Report::JsonAverage})
    {
        WeatherData view{};
        project(view, summary, plan, input, report);
        assert(view.visable == (fromRowFour & ~(WX_RAIN24HR | WX_RAIN_GMT)));
    }

    // A disabled binding or a channel beyond the rows is absent too.
    Plan narrow{};
    narrow.fields[3] = {SENSOR_NUMBER + 1, false};
    narrow.fields[5] = {4, false};  // rain24hr is never projected from a row
    WeatherData view{};
    project(view, summary, narrow, input, Report::Aprs);
    assert(view.visable == 0);
}

// Rain row on channel 7 as in doc/sensor-weather-design.md.
struct RainStation {
    Plan plan{};
    Readings readings{};
    History history{};
    Summary summary{};
    RainEntry entries[rainCapacity]{};
    uint32_t cycle = 0;
    uint32_t revision = 0;

    RainStation()
    {
        plan.fields[4] = {7, false};
        plan.fields[3] = {3, false};
        readings.inputsVersion = 1;
        readings.visible = (1u << 6) | (1u << 2);
        readings.rows[6].sourceEpoch = 1;
        readings.rows[2].sourceEpoch = 1;
    }

    void step(double rain)
    {
        readings.rows[6].sample = rain;
        ++cycle;
        const SensorSnapshot input{readings, ++revision, 0};
        assert(advance(history, summary, plan, input, {cycle, 100000 + int64_t(cycle) * 60, 1, entries}));
    }
};

void sourceEpochRebasesOnlyThatRow()
{
    RainStation station;
    station.step(12.0);  // A fresh history counts its first source from zero.
    station.step(12.6);
    assert(station.summary.rain24hr == 12.6F && station.summary.rain == 12.6F);

    // A new epoch on another row leaves the rain baseline alone.
    station.readings.rows[2].sourceEpoch = 2;
    station.step(13.0);
    assert(std::fabs(station.summary.rain24hr - 13.0F) < 1e-5F);

    // The rain row restarts as a new source with a lifetime total of 500.
    station.readings.rows[6].sourceEpoch = 2;
    station.readings.visible &= ~(1u << 6);
    station.step(0.0);   // Invalid with the new epoch: nothing counted yet.
    assert(std::fabs(station.summary.rain24hr - 13.0F) < 1e-5F);
    station.readings.visible |= 1u << 6;
    station.step(500.0);  // Rebased, not counted.
    assert(std::fabs(station.summary.rain24hr - 13.0F) < 1e-5F);
    assert(station.summary.rain == 500.0F && station.history.rainEpoch == 2);
    station.step(500.5);
    assert(std::fabs(station.summary.rain24hr - 13.5F) < 1e-5F);
    assert(std::fabs(station.summary.rainMidnight - 13.5F) < 1e-5F);

    // Moving the binding to another channel is also a new source.
    station.plan.fields[4] = {8, false};
    station.readings.visible |= 1u << 7;
    station.readings.rows[7] = {70.0, 0, 0, 0, 1, 1};
    station.step(500.5);
    assert(std::fabs(station.summary.rain24hr - 13.5F) < 1e-5F);
    assert(station.summary.rain == 70.0F && station.history.rainChannel == 8);
}

void recalibrationKeepsCounts()
{
    RainStation station;
    station.step(4.0);
    station.step(4.5);
    // Calibration change on the same source: the producer invalidates the
    // row, keeps its accumulated value and keeps the epoch.
    station.readings.visible &= ~(1u << 6);
    station.step(4.5);
    assert(station.summary.rain24hr == 4.5F && station.history.lastRain == 4.5F);
    station.readings.visible |= 1u << 6;
    station.step(5.25);  // New pulses at the new calibration.
    assert(station.summary.rain24hr == 5.25F && station.history.rainEpoch == 1);
    assert(station.summary.rainMidnight == 5.25F);
}

void intervalBoundaryDoesNotDuplicate()
{
    // Legacy: an interval boundary zeroes the baseline and recounts.
    WeatherData data{};
    legacy::History legacyHistory{};
    RainEntry legacyEntries[rainCapacity]{};
    const int64_t start = 1700006400 - 120;
    legacy::accumulate(data, legacyHistory, 5, {start, 1, 100, legacyEntries});
    legacy::accumulate(data, legacyHistory, 5, {start + 100, 1, 100, legacyEntries});
    legacy::accumulate(data, legacyHistory, 5, {start + 200, 1, 100, legacyEntries});
    assert(data.rain24hr == 15);

    RainStation station;
    for (int i = 0; i < 6; ++i)
        station.step(5.0);
    assert(station.summary.rain24hr == 5.0F && station.summary.rainMidnight == 5.0F);
    assert(station.history.count == 6);

    // Day change resets only the midnight total.
    station.readings.rows[6].sample = 6.0;
    const SensorSnapshot input{station.readings, 99, 0};
    assert(advance(station.history, station.summary, station.plan, input,
                   {77, 100000 + 7 * 60, 2, station.entries}));
    assert(station.summary.rain24hr == 6.0F && station.summary.rainMidnight == 1.0F);

    // Without storage the delta is not recorded, as on the legacy path.
    History bare{};
    Summary summary{};
    assert(advance(bare, summary, station.plan, input, {1, 200000, 2, nullptr}));
    assert(bare.count == 0 && summary.rain24hr == 0 && summary.rain == 6.0F && bare.lastRain == 6.0F);
}

void loggerRuleTruthTable()
{
    for (int average = 0; average < 2; ++average)
        for (int shortAverage = 0; shortAverage < 2; ++shortAverage)
            for (int has = 0; has < 2; ++has)
            {
                Readings input{};
                input.visible = 1u << 5;
                input.averaged = has ? 1u << 5 : 0;
                input.rows[5].sample = 1.25;
                input.rows[5].average = 8.5;
                double value = -1;
                const uint16_t shortRows = shortAverage ? 1u << 5 : 0;
                assert(logValue(input, {6, average != 0}, shortRows, value) == LogCell::Value);
                const bool sample = (average && shortAverage) || !has;
                assert(value == (sample ? 1.25 : 8.5));
                // The WX rule differs: average only if requested and present.
                double wx = 0;
                assert(readValue(input, {6, average != 0}, wx));
                assert(wx == (average && has ? 8.5 : 1.25));
                // Another row's interval bit has no effect.
                assert(logValue(input, {6, average != 0}, uint16_t(~shortRows & 0x3ff), value) ==
                       LogCell::Value);
                assert(value == ((average && !shortAverage) || !has ? 1.25 : 8.5));
            }

    Readings input{};
    input.visible = 1u << (SENSOR_NUMBER - 1);
    input.rows[SENSOR_NUMBER - 1].sample = 3;
    double value = -1;
    assert(logValue(input, {0, false}, 0, value) == LogCell::Skip && value == -1);
    assert(logValue(input, {SENSOR_NUMBER + 1, false}, 0, value) == LogCell::Skip);
    assert(logValue(input, {255, true}, 0xffff, value) == LogCell::Skip && value == -1);
    assert(logValue(input, {1, false}, 0, value) == LogCell::Invalid && value == 0);
    assert(logValue(input, {SENSOR_NUMBER, false}, 0, value) == LogCell::Value && value == 3);
}

void revisionsAreNotMixed()
{
    Station station;
    station.rows[2].sample = 30;  // gust peak of revision 41
    History history{};
    Summary summary{};
    const Plan plan = planFor(station.fields);
    const SensorSnapshot cycleInput = toSnapshot(station.rows, 41, 3);
    assert(advance(history, summary, plan, cycleInput, {80, 1000, 1, station.entries}));

    station.rows[2].sample = 2;
    station.rows[3].sample = -40;
    station.rows[3].timeAvg = 0;
    const SensorSnapshot newer = toSnapshot(station.rows, 42, 3);
    WeatherData view{};
    project(view, summary, plan, newer, Report::Aprs);
    // Revision 42 supplies only its own rows; no cycle-80 gust or rain.
    assert(!(view.visable & (WX_WIND_GUST | WX_RAIN)) && (view.visable & WX_TEMP));
    assert(view.temperature == -40.0F && view.windgust == 0 && view.rain == 0);

    const SensorSnapshot otherConfig = toSnapshot(station.rows, 41, 4);
    project(view, summary, plan, otherConfig, Report::Aprs);
    assert(!(view.visable & (WX_WIND_GUST | WX_RAIN)));

    project(view, summary, plan, cycleInput, Report::Aprs);
    assert((view.visable & WX_WIND_GUST) && view.windgust == 30.0F);
    // JSON at another time reads the newest rows directly.
    project(view, summary, plan, newer, Report::JsonSample);
    assert((view.visable & WX_WIND_GUST) && view.windgust == 2.0F);
}

// Between reports: every field reads back what a report would carry.
void liveView()
{
    for (size_t field = 0; field < fieldCount; ++field)
    {
        SensorSnapshot input{};
        input.revision = 9;
        input.value.inputsVersion = 3;
        input.value.visible = 1;
        input.value.rows[0].sample = 7;
        Plan plan;
        plan.fields[field] = {1, false};
        Summary summary{};
        summary.cycle = 1;
        summary.revision = 8;
        summary.inputsVersion = 3;
        summary.gust = 40;
        summary.rain = 50;
        const uint32_t flag = uint32_t{1} << field;
        WeatherData view;
        float value = -1;
        project(view, summary, plan, input, Report::Live);
        const bool derived = flag == WX_RAIN24HR || flag == WX_RAIN_GMT;
        assert(fieldValue(view, flag, value) == !derived);
        assert(value == (derived ? -1 : flag == WX_WIND_GUST ? 40 : 7));
        for (uint32_t other = 1; other <= WX_VSOLAR; other <<= 1)
            assert(other == flag || !fieldValue(view, other, value));
        // The gust of other sensors is not one of these.
        summary.inputsVersion = 2;
        project(view, summary, plan, input, Report::Live);
        assert(fieldValue(view, flag, value) == !(derived || flag == WX_WIND_GUST));
    }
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
    snapshotReadEquivalence();
    legacyByteIdentity();
    advanceOnceRenderTwice();
    jsonAverageDoesNotAdvance();
    invalidRowsAreAbsent();
    sourceEpochRebasesOnlyThatRow();
    recalibrationKeepsCounts();
    intervalBoundaryDoesNotDuplicate();
    loggerRuleTruthTable();
    revisionsAreNotMixed();
    liveView();
    std::puts("weather core OK");
}
