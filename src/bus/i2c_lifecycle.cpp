#include "i2c_lifecycle.h"

namespace fw::bus {
namespace {

using Decision = fsm::Decision<I2cState, I2cReason>;

constexpr bool validPins(I2cProfile profile) noexcept
{
    return profile.sda >= 0 && profile.scl >= 0 && profile.sda != profile.scl;
}

constexpr bool samePins(I2cProfile a, I2cProfile b) noexcept
{
    return a.sda == b.sda && a.scl == b.scl;
}

} // namespace

I2cEligibility I2cLifecycle::eligibility(bool enabled, I2cProfile request) const noexcept
{
    if (!enabled)
        return I2cEligibility::Disabled;
    if (!validPins(request))
        return I2cEligibility::InvalidPins;
    switch (state()) {
    case I2cState::Closed:
    case I2cState::Failed:
        return I2cEligibility::NeedsStart;
    case I2cState::Starting:
        return I2cEligibility::Starting;
    case I2cState::Ready:
        return samePins(profile_, request) ? I2cEligibility::Ready : I2cEligibility::PinConflict;
    case I2cState::Unverified:
        return I2cEligibility::Unverified;
    }
    return I2cEligibility::Unverified;
}

fsm::Outcome I2cLifecycle::requestStart(I2cProfile request, I2cHardwareState observed, uint32_t nowMs) noexcept
{
    return machine_.dispatch(I2cEvent::RequestStart, nowMs,
        [&](I2cState current, I2cEvent) {
            switch (current) {
            case I2cState::Starting:
                return Decision::defer(I2cReason::StartInProgress);
            case I2cState::Ready:
                if (observed == I2cHardwareState::Stopped)
                    return Decision::transition(I2cState::Failed, I2cReason::BusLost);
                if (observed != I2cHardwareState::Running)
                    return Decision::transition(I2cState::Unverified, I2cReason::HardwareUnverified);
                if (!validPins(request))
                    return Decision::reject(I2cReason::InvalidPins);
                return samePins(profile_, request) ? Decision::unchanged(I2cReason::AlreadyReady)
                                                   : Decision::reject(I2cReason::PinConflict);
            case I2cState::Closed:
            case I2cState::Failed:
            case I2cState::Unverified:
                if (!validPins(request))
                    return Decision::reject(I2cReason::InvalidPins);
                if (observed == I2cHardwareState::Stopped)
                    return Decision::transition(I2cState::Starting, I2cReason::StartRequested);
                if (current == I2cState::Unverified)
                    return Decision::reject(I2cReason::HardwareUnverified);
                return Decision::transition(I2cState::Unverified, I2cReason::HardwareUnverified);
            }
            return Decision::reject(I2cReason::HardwareUnverified);
        }, fsm::NoHook{},
        [&](I2cState, I2cState next, I2cEvent) {
            profile_ = next == I2cState::Starting ? request : I2cProfile{};
        });
}

fsm::Outcome I2cLifecycle::finishStart(bool beginOk, I2cHardwareState observed,
                                       uint32_t startupClockHz, uint32_t nowMs) noexcept
{
    return machine_.dispatch(I2cEvent::BeginResult, nowMs,
        [&](I2cState current, I2cEvent) {
            if (current != I2cState::Starting)
                return Decision::reject(I2cReason::NoStartPending);
            if (beginOk && observed == I2cHardwareState::Running)
                return Decision::transition(I2cState::Ready, I2cReason::BeginSucceeded);
            if (observed == I2cHardwareState::Stopped)
                return Decision::transition(I2cState::Failed, I2cReason::BeginFailed);
            return Decision::transition(I2cState::Unverified, I2cReason::HardwareUnverified);
        }, fsm::NoHook{},
        [&](I2cState, I2cState next, I2cEvent) {
            if (next == I2cState::Ready) {
                profile_.clockHz = startupClockHz;
                if (++generation_ == 0)
                    ++generation_; // Reserve zero for an unavailable generation.
            } else {
                profile_ = {};
            }
        });
}

} // namespace fw::bus
