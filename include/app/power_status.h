#pragma once

#include <cstddef>
#include "core/fsm.h"

namespace fw::power {

enum class State : uint8_t { Awake, ParkedA, SleepingB, RestoreA, RestoreB, Starting };
enum class Event : uint8_t {
    Init, SleepCheck, EnterA, EnterB, EnterC, WakeCheckA, ForceA, WakeB,
    RestoreResult, WorkersMissing, WorkerStartResult, Shutdown
};
enum class Reason : uint8_t {
    None, InvalidTransition, BatteryCut, SettingsBusy, TxBusy, PauseBusy,
    ConfigChanged, NetworkBusy, ManualSuspend, SocketBusy, ClockBusy,
    BoardRailFailed, GpioBusy, PmuRailFailed, CreateFailed, Activity, SensorBusy,
    I2cBusy, PmuUnavailable, I2cResumeFailed, RadioBusy, UsbHost
};

using Snapshot = fsm::Snapshot<State, Event, Reason>;

// Task-context diagnostic read. Returns a coherent copy of the lifecycle.
Snapshot readLifecycleSnapshot();

// Longest line is 123 characters plus NUL. Line endings belong to the caller.
constexpr size_t kPowerStatusCapacity = 128;
size_t formatPowerStatus(char *out, size_t capacity, const Snapshot &snapshot);

} // namespace fw::power
