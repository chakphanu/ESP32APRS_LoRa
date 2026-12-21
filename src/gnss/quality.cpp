#include "gnss/quality.h"
#include "quality_internal.h"
#include <TinyGPS++.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>

namespace fw::gnss {
namespace {

portMUX_TYPE qualityMux = portMUX_INITIALIZER_UNLOCKED;
FixQuality latestQuality{};

} // namespace

FixQuality fixQuality()
{
    portENTER_CRITICAL(&qualityMux);
    const FixQuality snapshot = latestQuality;
    portEXIT_CRITICAL(&qualityMux);
    return snapshot;
}

void updateFixQuality(TinyGPSPlus &gps)
{
    if (!gps.satellites.isUpdated() && !gps.hdop.isUpdated())
        return;

    // These accessors clear the update flags on the parser owned by taskGPS.
    const FixQuality snapshot{gps.satellites.value(), gps.hdop.value()};
    portENTER_CRITICAL(&qualityMux);
    latestQuality = snapshot;
    portEXIT_CRITICAL(&qualityMux);
}

} // namespace fw::gnss
