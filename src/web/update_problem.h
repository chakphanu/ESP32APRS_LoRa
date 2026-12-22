#pragma once

#include "problem.h"
#include "app/firmware_update.h"

namespace fw::web {

// Why beginUpdate() refused.
constexpr Problem problemOf(UpdateStart refused)
{
    return refused == UpdateStart::OnTrial
        ? Problem{"update_on_trial", "New settings are on trial, and the device may restart. Confirm them, or restart the device to get the old ones back"}
        : Problem{"update_busy", "Another update is running, or the device is about to restart"};
}

} // namespace fw::web
