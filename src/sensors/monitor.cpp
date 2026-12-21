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

void captureMonitor(Monitor &out)
{
    out.labelsAvailable = false;
    out.readingsAvailable = false;
    uint32_t version;
    {
        fw::settings::Read read;
        if (!read && fw::settings::editsAvailable())
        {
            for (auto &label : out.labels)
                label = {};
            return;
        }

        for (unsigned row = 0; row < SENSOR_NUMBER; ++row)
        {
            const auto &settings = config.sensor[row];
            auto &label = out.labels[row];
            static_assert(sizeof(label.parm) == sizeof(settings.parm) + 1);
            static_assert(sizeof(label.unit) == sizeof(settings.unit) + 1);
            label.enabled = settings.enable;
            std::memcpy(label.parm, settings.parm, sizeof(settings.parm));
            std::memcpy(label.unit, settings.unit, sizeof(settings.unit));
            label.parm[sizeof(settings.parm)] = '\0';
            label.unit[sizeof(settings.unit)] = '\0';
        }
        version = requestedInputsVersion();
        out.labelsAvailable = true;
    }

    out.readingsAvailable = copySamples(out.snapshot, version) == fw::data::ReadStatus::Ok;
}

} // namespace fw::sensor
