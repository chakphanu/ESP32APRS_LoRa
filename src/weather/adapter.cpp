#include "weather.h"
#include "app/memory_ledger.h"
#include "core/features.h"
#include "weather/live.h"
#include "weather/report.h"
#include "core.h"
#include "format.h"
#include "config.h"
#include "config_persistence.h"
#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <cmath>
#include <new>
#include <stdlib.h>
#include <time.h>

// Written by the APRS report owner in taskAPRS when it selects a position.
float mslAltitude = 0.0F;

namespace {

using fw::data::ReadStatus;
using fw::wx::Binding;
using fw::wx::RainEntry;
using fw::wx::Report;
using fw::wx::ReportFrame;

static_assert(WX_VSOLAR == (1u << (WX_SENSOR_NUM - 1)), "Weather mapping size changed");

// taskAPRS owns the history, the summary of the last advanced cycle and the
// cycle counter. Renderers read the summary; only advanceCycle writes it.
fw::wx::History history{};
fw::wx::Summary summary{};
// A copy of the summary for other tasks.
fw::wx::Summary published{};
portMUX_TYPE publishedMux = portMUX_INITIALIZER_UNLOCKED;
uint32_t cycleId = 0;

// The first cycle with a rain sensor takes the ring, and it lives for the boot.
// Cold allocation can be retried after failure.
RainEntry *rainStorage(bool wanted)
{
    static RainEntry *entries = nullptr;
    if (entries || !wanted)
        return entries;
    if (fw::feature::psram)
        entries = static_cast<RainEntry *>(ps_calloc(fw::wx::rainCapacity, sizeof(RainEntry)));
    if (!entries)
        entries = static_cast<RainEntry *>(calloc(fw::wx::rainCapacity, sizeof(RainEntry)));
    fw::memory::noteBlock("Rain history", entries, fw::wx::rainCapacity * sizeof(RainEntry));
    return entries;
}

int dayKey(time_t now)
{
    struct tm utc;
    if (!gmtime_r(&now, &utc))
        return -1;
    return (utc.tm_year + 1900) * 1000 + utc.tm_yday;
}

// The legacy facades below need only the bindings and the inputs version.
struct FieldPlan {
    fw::wx::Plan fields;
    uint32_t inputsVersion;
};

bool captureFields(FieldPlan &plan)
{
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
        return false;
    fw::wx::readBindings(plan.fields);
    plan.inputsVersion = fw::sensor::requestedInputsVersion();
    return true;
}

// Project-only legacy read: the latest snapshot with the last cycle summary.
// Gust and rain appear only if that summary was taken from the same revision.
bool readLatest(Report report, WeatherData &view)
{
    FieldPlan plan;
    if (!captureFields(plan))
        return false;
    fw::sensor::SensorSnapshot input;
    if (fw::sensor::copyCurrent(input, plan.inputsVersion) != ReadStatus::Ok)
        return false;
    fw::wx::project(view, summary, plan.fields, input, report);
    return true;
}

void emptyOutput(char *out, size_t capacity)
{
    if (out && capacity)
        out[0] = '\0';
}

} // namespace

namespace fw::wx {

ReportFrame *reportFrame()
{
    static ReportFrame *frame = nullptr;
    if (!frame)
    {
        frame = new (std::nothrow) ReportFrame{};
        fw::memory::noteBlock("Weather report", frame, sizeof(ReportFrame));
    }
    return frame;
}

void readBindings(Plan &plan)
{
    for (size_t i = 0; i < fieldCount; ++i)
    {
        uint8_t row = config.wx_sensor_enable[i] ? config.wx_sensor_ch[i] : 0;
        // Nobody knows what such a row measures.
        if (row && row <= SENSOR_NUMBER && config.sensor[row - 1].type == SENSOR_OTHER)
            row = 0;
        plan.fields[i] = {row, config.wx_sensor_avg[i]};
    }
}

ReadStatus readSensors(ReportFrame &frame)
{
    return fw::sensor::copyCurrent(frame.sensors, frame.plan.inputsVersion);
}

bool advanceCycle(const ReportFrame &frame)
{
    const time_t now = time(nullptr);
    RainEntry *entries = rainStorage(measuresRain(frame.plan.bindings));
    uint32_t id = cycleId + 1;
    if (id == 0)
        id = 1;
    const Cycle cycle{id, static_cast<int64_t>(now), entries ? dayKey(now) : -1, entries};
    if (!advance(history, summary, frame.plan.bindings, frame.sensors, cycle))
        return false;
    portENTER_CRITICAL(&publishedMux);
    published = summary;
    portEXIT_CRITICAL(&publishedMux);
    cycleId = id;
    return true;
}

uint32_t lastCycle()
{
    return cycleId;
}

bool captureLive(Live &out)
{
    out = {};
    FieldPlan plan;
    {
        const fw::settings::Read read;
        if (!read && fw::settings::editsAvailable())
            return false;
        readBindings(plan.fields);
        plan.inputsVersion = fw::sensor::requestedInputsVersion();
    }
    for (size_t i = 0; i < fieldCount; ++i)
        if ((out.row[i] = plan.fields.fields[i].channel))
            out.bound |= uint32_t{1} << i;

    fw::sensor::SensorSnapshot input;
    if (fw::sensor::copyLatest(input, plan.inputsVersion) != ReadStatus::Ok)
        return true;
    portENTER_CRITICAL(&publishedMux);
    const Summary last = published;
    portEXIT_CRITICAL(&publishedMux);
    WeatherData view;
    project(view, last, plan.fields, input, Report::Live);
    const uint32_t now = millis();
    for (size_t i = 0; i < fieldCount; ++i)
    {
        if (!fieldValue(view, uint32_t{1} << i, out.values[i]) || !std::isfinite(out.values[i]))
            continue;
        out.valid |= uint32_t{1} << i;
        // A value is visible only with a sensor that exists.
        const unsigned row = plan.fields.fields[i].channel - 1u;
        if (input.value.rows[row].overdue(now))
            out.old |= uint32_t{1} << i;
    }
    return true;
}

size_t renderAprs(ReportFrame &frame, char *out, size_t capacity)
{
    project(frame.view, summary, frame.plan.bindings, frame.sensors, Report::Aprs);
    return formatAprs(frame.view, mslAltitude, out, capacity);
}

size_t renderJson(ReportFrame &frame, bool average, char *out, size_t capacity)
{
    project(frame.view, summary, frame.plan.bindings, frame.sensors, average ? Report::JsonAverage : Report::JsonSample);
    const time_t now = time(nullptr);
    return formatJson(frame.view, mslAltitude, static_cast<int64_t>(now), out, capacity);
}

} // namespace fw::wx

int getRawWx(char *out, size_t capacity)
{
    if (!out || !capacity)
        return 0;
    WeatherData view;
    if (!readLatest(Report::Aprs, view))
    {
        emptyOutput(out, capacity);
        return 0;
    }
    return static_cast<int>(fw::wx::formatAprs(view, mslAltitude, out, capacity));
}

int getRawWx(char *out)
{
    return getRawWx(out, 300);
}

int getWxJson(char *out, size_t capacity, bool average)
{
    if (!out || !capacity)
        return 0;
    WeatherData view;
    if (!readLatest(average ? Report::JsonAverage : Report::JsonSample, view))
    {
        emptyOutput(out, capacity);
        return 0;
    }
    const time_t now = time(nullptr);
    return static_cast<int>(fw::wx::formatJson(view, mslAltitude, static_cast<int64_t>(now), out, capacity));
}

int getWxJson(char *out, bool average)
{
    return getWxJson(out, 500, average);
}
