#include <cassert>
#include <cstring>
#include <string>
#include "app/power_status.h"

int main()
{
    using namespace fw::power;
    const char *states[] = {"Awake", "ParkedA", "SleepingB", "RestoreA", "RestoreB", "Starting"};
    const char *events[] = {"Init", "SleepCheck", "EnterA", "EnterB", "EnterC", "WakeCheckA", "ForceA",
                            "WakeB", "RestoreResult", "WorkersMissing", "WorkerStartResult", "Shutdown"};
    const char *reasons[] = {"None", "InvalidTransition", "BatteryCut", "SettingsBusy", "TxBusy", "PauseBusy",
                             "ConfigChanged", "NetworkBusy", "ManualSuspend", "SocketBusy", "ClockBusy",
                             "BoardRailFailed", "GpioBusy", "PmuRailFailed", "CreateFailed", "Activity", "SensorBusy",
                             "I2cBusy", "PmuUnavailable", "I2cResumeFailed", "RadioBusy", "UsbHost"};
    const char *outcomes[] = {"Changed", "Unchanged", "Rejected", "Deferred", "Retry", "Reentrant"};
    char text[kPowerStatusCapacity];
    size_t longest = 0;
    for (size_t s = 0; s < sizeof(states) / sizeof(states[0]); ++s)
        for (size_t e = 0; e < sizeof(events) / sizeof(events[0]); ++e)
            for (size_t r = 0; r < sizeof(reasons) / sizeof(reasons[0]); ++r)
                for (size_t o = 0; o < sizeof(outcomes) / sizeof(outcomes[0]); ++o)
                {
                    const Snapshot snap{State(s), Event(e), Reason(r), fw::fsm::Outcome(o), UINT32_MAX, UINT16_MAX};
                    const std::string expected = std::string("POWERFSM state=") + states[s] +
                        " event=" + events[e] + " reason=" + reasons[r] + " outcome=" + outcomes[o] +
                        " since_ms=4294967295 retry=65535";
                    const size_t bytes = formatPowerStatus(text, sizeof(text), snap);
                    assert(bytes == expected.size() && text == expected);
                    if (bytes > longest)
                        longest = bytes;
                    assert(formatPowerStatus(text, bytes + 1, snap) == bytes && text == expected);
                    assert(!formatPowerStatus(text, bytes, snap) && text[0] == '\0');
                }
    assert(longest == 123);
    const Snapshot initial{State::Awake, Event::Init, Reason::None, fw::fsm::Outcome::Unchanged, 0, 0};
    const Snapshot invalid{State(255), Event(255), Reason(255), fw::fsm::Outcome(255), 0, 0};
    assert(formatPowerStatus(text, sizeof(text), initial));
    assert(std::strcmp(text, "POWERFSM state=Awake event=Init reason=None outcome=Unchanged since_ms=0 retry=0") == 0);
    assert(formatPowerStatus(text, sizeof(text), invalid));
    assert(std::strcmp(text, "POWERFSM state=Unknown event=Unknown reason=Unknown outcome=Unknown since_ms=0 retry=0") == 0);
    assert(!formatPowerStatus(text, 1, initial) && text[0] == '\0');
    assert(!formatPowerStatus(text, 0, initial));
    assert(!formatPowerStatus(nullptr, sizeof(text), initial));
}
