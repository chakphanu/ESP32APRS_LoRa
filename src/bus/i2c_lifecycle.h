#pragma once

#include "core/fsm.h"

namespace fw::bus {

struct I2cProfile {
    int8_t sda = -1;
    int8_t scl = -1;
    uint32_t clockHz = 0;
};

enum class I2cHardwareState : uint8_t { Stopped, Running, Unknown };
enum class I2cState : uint8_t { Closed, Starting, Ready, Failed, Unverified };
enum class I2cEvent : uint8_t { Initial, RequestStart, BeginResult };
enum class I2cReason : uint8_t {
    Initial, InvalidPins, StartRequested, StartInProgress, AlreadyReady, PinConflict,
    HardwareUnverified, BusLost, BeginSucceeded, BeginFailed, NoStartPending
};
enum class I2cEligibility : uint8_t {
    Disabled, InvalidPins, NeedsStart, Starting, Ready, PinConflict, Unverified
};

struct I2cSnapshot {
    fsm::Snapshot<I2cState, I2cEvent, I2cReason> lifecycle;
    I2cProfile active;
};

// The caller owns one instance per supported physical controller and resolves
// explicit GPIO pins. The owner serializes calls and observation, including
// the entire synchronous requestStart / hardware begin / finishStart sequence.
class I2cLifecycle {
public:
    constexpr explicit I2cLifecycle(uint32_t nowMs = 0) noexcept
        : machine_(I2cState::Closed, I2cEvent::Initial, I2cReason::Initial, nowMs) {}

    constexpr I2cState state() const noexcept { return machine_.state(); }
    // Retain the count of verified starts through losses and failed retries.
    constexpr uint32_t generation() const noexcept { return generation_; }
    constexpr I2cSnapshot snapshot() const noexcept
    {
        return {machine_.snapshot(), state() == I2cState::Ready ? profile_ : I2cProfile{}};
    }

    // Consumer admission uses the last confirmed mapping. Frequency changes
    // do not change this mapping or assert a new clock. Disabling a consumer
    // has no effect on the lifetime of the shared physical bus.
    I2cEligibility eligibility(bool enabled, I2cProfile request) const noexcept;

    // Begin hardware only on Changed with state() == Starting. Confirm that
    // the bus is stopped before requesting a new start. Report Unknown when
    // a running controller's mapping cannot be verified.
    fsm::Outcome requestStart(I2cProfile request, I2cHardwareState observed, uint32_t nowMs) noexcept;

    // Report the outcome of that synchronous begin. The observed effective
    // startup clock uses zero if unavailable. No asynchronous completion is
    // retained. A successful begin also requires a verified running bus.
    fsm::Outcome finishStart(bool beginOk, I2cHardwareState observed,
                             uint32_t startupClockHz, uint32_t nowMs) noexcept;

private:
    fsm::Machine<I2cState, I2cEvent, I2cReason> machine_;
    // Pending request while Starting; observed startup profile while Ready.
    I2cProfile profile_;
    uint32_t generation_ = 0;
};

} // namespace fw::bus
