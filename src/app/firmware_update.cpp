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

} // namespace fw
