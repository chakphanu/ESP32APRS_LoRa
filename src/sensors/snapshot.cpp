#include "publication.h"
#include "rtos/latest.h"
#include "sensor.h"
#include "row_table.h"
#include "sensors/lifecycle.h"
#include <Arduino.h>
#include <atomic>
#include <esp_timer.h>

namespace fw::sensor {
namespace {

constexpr uint16_t allRows = (uint32_t{1} << SENSOR_NUMBER) - 1;

struct RowIdentity {
    uint32_t sampleSeq = 0;
    uint32_t sourceEpoch = 1;
    uint32_t sampledS = 0; // Uptime of the newest sample.
};

fw::data::Latest<Readings> latest;
RowIdentity identities[SENSOR_NUMBER];
uint32_t acceptedVersion = 0;
uint16_t dirtyRows = 0;
uint16_t averagedRows = 0;
bool dirty = false;
std::atomic<bool> resetPending{false};

void increment(uint32_t &value)
{
    if (++value == 0)
        ++value;
}

} // namespace

bool initializeSnapshots()
{
    return latest.initialize();
}

void withdrawSnapshots()
{
    latest.invalidate();
}

void beginResetPublication()
{
    resetPending.store(true);
}

bool resetPublicationPending()
{
    return resetPending.load();
}

void acceptSnapshotInputs(uint32_t version, uint16_t identity, uint16_t preserveRain,
                          bool invalidateAll, bool resetAll)
{
    if (version != acceptedVersion)
    {
        acceptedVersion = version;
        dirty = true;
    }
    if (identity || invalidateAll)
    {
        // A failed try-lock must never leave withdrawn measurements visible.
        // Retain the pending masks until the row owner commits again.
        withdrawSnapshots();
        dirtyRows |= invalidateAll ? allRows : identity;
        averagedRows &= ~(resetAll ? allRows : identity);
        for (int row = 0; row < SENSOR_NUMBER; ++row)
            if ((identity & ~preserveRain) & (uint16_t{1} << row))
                increment(identities[row].sourceEpoch);
        dirty = true;
    }
}

void invalidateSnapshotRows()
{
    withdrawSnapshots();
    dirtyRows |= allRows;
    dirty = true;
}

void recordSnapshotRead(const ReadChanges &changes)
{
    const uint16_t changed = changes.applied | changes.invalidated | changes.missing;
    if (!changed)
        return;
    const uint32_t uptimeS = static_cast<uint32_t>(esp_timer_get_time() / 1000000);
    for (int row = 0; row < SENSOR_NUMBER; ++row)
        if (changes.applied & (uint16_t{1} << row))
        {
            increment(identities[row].sampleSeq);
            identities[row].sampledS = uptimeS;
        }
    averagedRows = (averagedRows & ~changes.invalidated) | changes.averaged;
    dirtyRows |= changed;
    dirty = true;
}

void flushSnapshots()
{
    if (!dirty || !acceptedVersion)
        return;

    if (latest.publishWith(millis(), [](Readings &out, uint32_t) {
            out.inputsVersion = acceptedVersion;
            out.averaged = averagedRows;
            for (int row = 0; row < SENSOR_NUMBER; ++row)
            {
                const uint16_t bit = uint16_t{1} << row;
                if (!(dirtyRows & bit))
                    continue;
                const auto &source = sen[row];
                auto &dest = out.rows[row];
                dest.sample = source.sample;
                dest.average = source.average;
                dest.sampledMs = source.visable ? source.timeSample : 0;
                dest.averagedMs = source.timeAvg;
                dest.sampleSeconds = source.sampleSeconds;
                dest.atLimit = source.atLimit;
                dest.missing = source.missing;
                dest.sampleSeq = identities[row].sampleSeq;
                dest.sourceEpoch = identities[row].sourceEpoch;
                dest.sampledS = identities[row].sampledS;
                if (source.visable)
                    out.visible |= bit;
                else
                    out.visible &= ~bit;
            }
        }))
    {
        dirtyRows = 0;
        dirty = false;
        if (resetPublicationPending())
            resetPending.store(false);
    }
}

namespace {

void copyInto(SensorSnapshot &out, const SensorSnapshot &value)
{
    out = value;
}

void copyInto(SampleSnapshot &out, const SensorSnapshot &value)
{
    out.revision = value.revision;
    out.publishedMs = value.publishedMs;
    out.value.inputsVersion = value.value.inputsVersion;
    out.value.visible = value.value.visible;
    for (unsigned i = 0; i < SENSOR_NUMBER; ++i)
        out.value.sample[i] = value.value.rows[i].sample;
}

enum class Rows { Visible, Current };

template <class Output>
fw::data::ReadStatus copyPublished(Output &out, uint32_t expected, Rows rows)
{
    using Status = fw::data::ReadStatus;
    return latest.copyWith([&out, expected, rows](const SensorSnapshot &value) {
        if (!expected || value.value.inputsVersion != expected ||
            resetRequested() || resetPublicationPending())
            return Status::ConfigChanged;
        copyInto(out, value);
        // The clock is read under the lock, so no sample is newer than it.
        if (rows == Rows::Current)
            out.value.visible = value.value.current(millis());
        return Status::Ok;
    });
}

} // namespace

fw::data::ReadStatus copyLatest(SensorSnapshot &out, uint32_t expectedInputsVersion)
{
    return copyPublished(out, expectedInputsVersion, Rows::Visible);
}

fw::data::ReadStatus copyCurrent(SensorSnapshot &out, uint32_t expectedInputsVersion)
{
    return copyPublished(out, expectedInputsVersion, Rows::Current);
}

fw::data::ReadStatus copyCurrent(SampleSnapshot &out, uint32_t expectedInputsVersion)
{
    return copyPublished(out, expectedInputsVersion, Rows::Current);
}

} // namespace fw::sensor
