#include "app/firmware_update.h"
#include "config_persistence.h"
#include <atomic>

namespace fw {
namespace {
std::atomic<bool> running{false};
}

UpdateStart beginUpdate()
{
    if (running.exchange(true))
        return UpdateStart::Busy;
    if (!settings::savesLocked())
        return UpdateStart::Ok;
    running = false;
    return UpdateStart::OnTrial;
}

void endUpdate() { running = false; }
bool updateRuns() { return running; }

const char *reasonOf(UpdateStart refused)
{
    return refused == UpdateStart::OnTrial
        ? "New settings are on trial, and the device may restart. Confirm them, or restart the device to get the old ones back"
        : "Another update is running, or the device is about to restart";
}

} // namespace fw
