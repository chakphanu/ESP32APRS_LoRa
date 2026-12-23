#include "app/power_status.h"

#include <charconv>
#include <cstring>

namespace fw::power {
namespace {

const char *name(State value)
{
    switch (value)
    {
    case State::Awake: return "Awake";
    case State::ParkedA: return "ParkedA";
    case State::SleepingB: return "SleepingB";
    case State::RestoreA: return "RestoreA";
    case State::RestoreB: return "RestoreB";
    case State::Starting: return "Starting";
    }
    return "Unknown";
}

const char *name(Event value)
{
    switch (value)
    {
    case Event::Init: return "Init";
    case Event::SleepCheck: return "SleepCheck";
    case Event::EnterA: return "EnterA";
    case Event::EnterB: return "EnterB";
    case Event::EnterC: return "EnterC";
    case Event::WakeCheckA: return "WakeCheckA";
    case Event::ForceA: return "ForceA";
    case Event::WakeB: return "WakeB";
    case Event::RestoreResult: return "RestoreResult";
    case Event::WorkersMissing: return "WorkersMissing";
    case Event::WorkerStartResult: return "WorkerStartResult";
    case Event::Shutdown: return "Shutdown";
    }
    return "Unknown";
}

const char *name(Reason value)
{
    switch (value)
    {
    case Reason::None: return "None";
    case Reason::InvalidTransition: return "InvalidTransition";
    case Reason::BatteryCut: return "BatteryCut";
    case Reason::SettingsBusy: return "SettingsBusy";
    case Reason::TxBusy: return "TxBusy";
    case Reason::PauseBusy: return "PauseBusy";
    case Reason::ConfigChanged: return "ConfigChanged";
    case Reason::NetworkBusy: return "NetworkBusy";
    case Reason::ManualSuspend: return "ManualSuspend";
    case Reason::SocketBusy: return "SocketBusy";
    case Reason::ClockBusy: return "ClockBusy";
    case Reason::BoardRailFailed: return "BoardRailFailed";
    case Reason::GpioBusy: return "GpioBusy";
    case Reason::PmuRailFailed: return "PmuRailFailed";
    case Reason::CreateFailed: return "CreateFailed";
    case Reason::Activity: return "Activity";
    case Reason::SensorBusy: return "SensorBusy";
    case Reason::I2cBusy: return "I2cBusy";
    case Reason::PmuUnavailable: return "PmuUnavailable";
    case Reason::I2cResumeFailed: return "I2cResumeFailed";
    case Reason::RadioBusy: return "RadioBusy";
    case Reason::UsbHost: return "UsbHost";
    }
    return "Unknown";
}

const char *name(fsm::Outcome value)
{
    switch (value)
    {
    case fsm::Outcome::Changed: return "Changed";
    case fsm::Outcome::Unchanged: return "Unchanged";
    case fsm::Outcome::Rejected: return "Rejected";
    case fsm::Outcome::Deferred: return "Deferred";
    case fsm::Outcome::Retry: return "Retry";
    case fsm::Outcome::Reentrant: return "Reentrant";
    }
    return "Unknown";
}

} // namespace

size_t formatPowerStatus(char *out, size_t capacity, const Snapshot &snapshot)
{
    if (!out || capacity == 0)
        return 0;

    // Decimal uint32_t and uint16_t need at most ten and five digits.
    char since[11];
    char retries[6];
    *std::to_chars(since, since + sizeof(since) - 1, snapshot.sinceMs).ptr = '\0';
    *std::to_chars(retries, retries + sizeof(retries) - 1, snapshot.retryCount).ptr = '\0';

    size_t used = 0;
    const char *const fields[] = {
        "POWERFSM state=", name(snapshot.state),
        " event=", name(snapshot.lastEvent),
        " reason=", name(snapshot.reason),
        " outcome=", name(snapshot.lastOutcome),
        " since_ms=", since, " retry=", retries
    };
    for (const char *field : fields)
    {
        const size_t length = std::strlen(field);
        if (length >= capacity - used)
        {
            out[0] = '\0';
            return 0;
        }
        std::memcpy(out + used, field, length);
        used += length;
    }
    out[used] = '\0';
    return used;
}

} // namespace fw::power
