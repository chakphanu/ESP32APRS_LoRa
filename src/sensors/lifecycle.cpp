#include "sensors/lifecycle.h"
#include "config_persistence.h"
#include <Arduino.h>
#include <freertos/task.h>
#include <atomic>

namespace fw::sensor {
namespace {

enum class Handoff : uint8_t { Stopped, Running, Requested, Parked, Wake };
std::atomic<Handoff> state{Handoff::Stopped};
std::atomic<bool> resetPending{false};

bool change(Handoff from, Handoff to)
{
    return state.compare_exchange_strong(from, to);
}

} // namespace

void prepareStart()
{
    state.store(Handoff::Running);
}

void stopped()
{
    state.store(Handoff::Stopped);
}

bool requestPark()
{
    return change(Handoff::Running, Handoff::Requested);
}

bool parked()
{
    return state.load() == Handoff::Parked;
}

void cancelPark()
{
    // If the worker beat cancellation, it is already at a safe point.
    if (!change(Handoff::Requested, Handoff::Running))
        change(Handoff::Parked, Handoff::Running);
}

void wake()
{
    change(Handoff::Parked, Handoff::Wake);
}

ParkClaim::ParkClaim()
{
    constexpr uint32_t timeoutMs = 120;
    const uint32_t start = millis();
    if (!requestPark())
        return;

    for (;;)
    {
        if (parked())
        {
            if (uint32_t(millis() - start) < timeoutMs)
            {
                acquired_ = true;
                return;
            }
            break;
        }
        if (uint32_t(millis() - start) >= timeoutMs)
            break;
        vTaskDelay(1);
    }
    cancelPark();
}

ParkClaim::~ParkClaim()
{
    if (acquired_)
        cancelPark();
}

bool acknowledgePark()
{
    return change(Handoff::Requested, Handoff::Parked);
}

bool waitAtBoundary()
{
    const Handoff current = state.load();
    if (current == Handoff::Running || current == Handoff::Stopped)
        return false;
    if (current == Handoff::Requested)
        acknowledgePark();
    while (parked())
        vTaskDelay(100 / portTICK_PERIOD_MS);
    return change(Handoff::Wake, Handoff::Running);
}

void requestReset()
{
    resetPending.store(true);
}

bool resetRequested()
{
    return resetPending.load();
}

bool settingsReadable()
{
    const fw::settings::Read read;
    return read || !fw::settings::editsAvailable();
}

bool takeReset(bool &reset)
{
    const fw::settings::Read read;
    if (!read && fw::settings::editsAvailable())
        return false;
    reset = resetPending.exchange(false);
    return true;
}

} // namespace fw::sensor
