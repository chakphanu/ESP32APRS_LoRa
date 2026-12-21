#include "position/ui.h"

#include "config.h"
#include "config_persistence.h"
#include "position/gnss.h"

namespace fw::position {

bool captureUiBasePosition(double &latitude, double &longitude)
{
    PositionSnapshot position{};
    // One-shot renders: bounded wait, then "--" rather than a fallback.
    const auto status = fw::gnss::capturePosition(position);
    switch (selectUiBase(status, position.value))
    {
    case UiBase::Gnss:
        latitude = position.value.latitude;
        longitude = position.value.longitude;
        return true;
    case UiBase::Fixed:
        break;
    case UiBase::Unavailable:
        return false;
    }

    // Copy both coordinates from one coherent configuration.
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
        return false;
    latitude = config.igate_lat;
    longitude = config.igate_lon;
    return true;
}

} // namespace fw::position
