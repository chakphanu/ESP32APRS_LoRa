#include "sensors/monitor.h"

#include "config.h"
#include "config_persistence.h"

#include <cmath>
#include <cstring>

namespace fw::sensor {

bool Monitor::sampleValid(unsigned row) const
{
    return readingsAvailable && snapshot.value.valid(row) &&
           labels[row].enabled && std::isfinite(snapshot.value.sample[row]);
}

bool DetailedMonitor::sampleValid(unsigned row) const
{
    return readingsAvailable && snapshot.value.valid(row) &&
           labels[row].enabled && std::isfinite(snapshot.value.rows[row].sample);
}

bool DetailedMonitor::averageValid(unsigned row) const
{
    return sampleValid(row) && snapshot.value.hasAverage(row) &&
           std::isfinite(snapshot.value.rows[row].average);
}

bool DetailedMonitor::sampleOld(unsigned row, uint32_t nowMs) const
{
    return sampleValid(row) && snapshot.value.rows[row].overdue(nowMs);
}

bool DetailedMonitor::sampleUnlikely(unsigned row) const
{
    return sampleValid(row) && (snapshot.value.rows[row].atLimit ||
                                !quantityOf(labels[row].type).inRange(snapshot.value.rows[row].sample));
}

namespace {

// Returns false with empty labels while the settings are being edited.
bool captureLabels(MonitorLabel (&labels)[SENSOR_NUMBER], uint32_t &version)
{
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
    {
        for (auto &label : labels)
            label = {};
        return false;
    }

    const uint16_t served = servedRows(config.sensor);
    for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
    {
        const auto &settings = config.sensor[row];
        auto &label = labels[row];
        static_assert(sizeof(label.parm) == sizeof(settings.parm) + 1);
        static_assert(sizeof(label.unit) == sizeof(settings.unit) + 1);
        label.enabled = settings.enable;
        label.served = served & (1u << row);
        label.type = settings.type;
        label.note = config.sensor_notes[row];
        label.digits = quantityOf(settings.type).digits;
        std::memcpy(label.parm, settings.parm, sizeof(settings.parm));
        std::memcpy(label.unit, settings.unit, sizeof(settings.unit));
        label.parm[sizeof(settings.parm)] = '\0';
        label.unit[sizeof(settings.unit)] = '\0';
    }
    version = requestedInputsVersion();
    return true;
}

} // namespace

void captureMonitor(Monitor &out)
{
    uint32_t version;
    out.labelsAvailable = captureLabels(out.labels, version);
    out.readingsAvailable = out.labelsAvailable &&
                            copyCurrent(out.snapshot, version) == fw::data::ReadStatus::Ok;
}

void captureMonitor(DetailedMonitor &out)
{
    uint32_t version;
    out.labelsAvailable = captureLabels(out.labels, version);
    out.readingsAvailable = out.labelsAvailable &&
                            copyLatest(out.snapshot, version) == fw::data::ReadStatus::Ok;
}

} // namespace fw::sensor
