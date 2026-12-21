#pragma once

#if defined(T_BEAM_S3_1W)
#include "core/fsm.h"
#include "sensors/fan.h"

namespace fw::sensor {

enum class FanPhase : uint8_t {
    Idle, Initializing, Sampling, Applying, KickPending, Kicking, Stopping, Parked
};

enum class FanEvent : uint8_t {
    Init, InitResult, Stop, StopResult, SampleDue, SampleInvalid, Unavailable,
    BindingLost, Apply, Kick, KickResult, DutyResult
};

enum class FanReason : uint8_t { Initial, Accepted, WrongPhase, InvalidSample, PwmFailed, BindingLost };
enum class FanOutputState : uint8_t { Unknown, Applied, Verified };
enum class FanAction : uint8_t { Keep, Write, Kick };

inline constexpr uint8_t fanDutyIdle = 25;

// The output record describes the last successful command and measurement.
// Its validity is independent of the operation in progress.
struct FanOutput {
    float temperature = 0.0F;
    uint8_t duty = 0;
    FanOutputState state = FanOutputState::Unknown;

    bool known() const { return state != FanOutputState::Unknown; }
    FanSnapshot snapshot() const { return {temperature, duty, state == FanOutputState::Verified}; }
};

struct FanCommand {
    float temperature;
    uint8_t duty;
    FanAction action;
};

inline FanCommand planFanOutput(float temperature, const FanOutput &previous)
{
    constexpr float tempStart = 40.0F;
    constexpr float tempStop = 35.0F;
    constexpr float tempFull = 60.0F;
    const bool running = previous.known() && previous.duty > fanDutyIdle;

    uint8_t requested = 0;
    if (temperature >= tempFull)
        requested = 100;
    else if (temperature >= tempStart)
    {
        const float ratio = (temperature - tempStart) / (tempFull - tempStart);
        requested = static_cast<uint8_t>(fanDutyIdle + ratio * (100 - fanDutyIdle));
    }
    else if (running && temperature > tempStop)
        requested = fanDutyIdle;

    if (previous.known() && requested == previous.duty)
        return {temperature, previous.duty, FanAction::Keep};

    // The existing output policy stops the fan for requests of 25% or less,
    // including the nominal hysteresis range.
    const uint8_t target = requested <= fanDutyIdle ? 0 : requested;
    const FanAction action = target > 0 && target < 50 && !running ? FanAction::Kick : FanAction::Write;
    return {temperature, target, action};
}

// The sensor worker owns operation dispatch and the pending command. The
// loop may stop it after park acknowledgement. Readers copy the output record
// under the same guard used for mutations. Keep all I/O outside that guard.
class FanCore {
public:
    constexpr FanCore() = default;

    FanPhase phase() const { return machine_.state(); }
    FanOutput output() const { return output_; }
    FanSnapshot snapshot() const { return output_.snapshot(); }

    bool beginInit(uint32_t now)
    {
        if (!dispatch(FanEvent::Init, now))
            return false;
        output_.state = FanOutputState::Unknown;
        hasSampleTime_ = false;
        return true;
    }

    bool finishInit(bool success, uint32_t now) { return finishZero(FanEvent::InitResult, success, now); }

    bool beginStop(uint32_t now)
    {
        if (!dispatch(FanEvent::Stop, now))
            return false;
        output_.state = FanOutputState::Unknown;
        return true;
    }

    bool finishStop(bool success, uint32_t now) { return finishZero(FanEvent::StopResult, success, now); }

    bool sampleDue(uint32_t now) const
    {
        return boundary(phase()) && (!hasSampleTime_ || uint32_t(now - lastRead_) >= 1000);
    }

    bool beginSample(uint32_t now)
    {
        if (!sampleDue(now) || !dispatch(FanEvent::SampleDue, now))
            return false;
        hasSampleTime_ = true;
        lastRead_ = now;
        return true;
    }

    bool invalidSample(uint32_t now)
    {
        if (!dispatch(FanEvent::SampleInvalid, now, FanReason::InvalidSample))
            return false;
        if (output_.known())
            output_.state = FanOutputState::Applied;
        return true;
    }

    bool unavailableSample(float temperature, uint32_t now)
    {
        if (!dispatch(FanEvent::Unavailable, now, FanReason::PwmFailed))
            return false;
        output_.temperature = temperature;
        output_.state = FanOutputState::Unknown;
        return true;
    }

    bool bindingLost(uint32_t now)
    {
        if (!dispatch(FanEvent::BindingLost, now, FanReason::BindingLost))
            return false;
        output_.state = FanOutputState::Unknown;
        return true;
    }

    // The synchronous worker prepares the command once outside the guard.
    // Retain its intended output until completion; results provide status,
    // not a replacement duty or temperature.
    bool beginOutput(const FanCommand &command, uint32_t now)
    {
        if (command.duty > 100 || (command.duty > 0 && command.duty <= fanDutyIdle))
            return false;
        if (command.action == FanAction::Keep && (!output_.known() || command.duty != output_.duty))
            return false;
        if (command.action == FanAction::Kick &&
            (command.duty == 0 || command.duty >= 50 || (output_.known() && output_.duty > fanDutyIdle)))
            return false;
        const auto event = command.action == FanAction::Kick ? FanEvent::Kick : FanEvent::Apply;
        if (!dispatch(event, now))
            return false;
        pendingTemperature_ = command.temperature;
        pendingDuty_ = command.duty;
        return true;
    }

    bool finishKick(bool success, uint32_t now)
    {
        if (!dispatch(FanEvent::KickResult, now, pwmReason(success)))
            return false;
        output_.temperature = pendingTemperature_;
        output_.state = success ? FanOutputState::Applied : FanOutputState::Unknown;
        if (success)
            output_.duty = 100;
        return true;
    }

    bool finishSample(bool applied, bool owned, uint32_t now)
    {
        if (owned && !applied)
            return false;
        FanReason reason = pwmReason(applied);
        if (applied && !owned)
            reason = FanReason::BindingLost;
        if (!dispatch(FanEvent::DutyResult, now, reason))
            return false;
        output_.temperature = pendingTemperature_;
        if (applied)
            output_.duty = pendingDuty_;
        output_.state = owned ? FanOutputState::Verified : FanOutputState::Unknown;
        return true;
    }

private:
    using Decision = fw::fsm::Decision<FanPhase, FanReason>;
    using Phase = FanPhase;
    using Event = FanEvent;
    using Reason = FanReason;

    static bool boundary(Phase phase) { return phase == Phase::Idle || phase == Phase::Parked; }

    static Reason pwmReason(bool success) { return success ? Reason::Accepted : Reason::PwmFailed; }

    bool finishZero(FanEvent event, bool success, uint32_t now)
    {
        if (!dispatch(event, now, pwmReason(success)))
            return false;
        output_.state = success ? FanOutputState::Applied : FanOutputState::Unknown;
        if (success)
            output_.duty = 0;
        return true;
    }

    static Decision rule(Phase phase, Event event, Reason reason)
    {
        switch (event)
        {
        case Event::Init:
            if (boundary(phase))
                return Decision::transition(Phase::Initializing, reason);
            break;
        case Event::InitResult:
            if (phase == Phase::Initializing)
                return Decision::transition(Phase::Idle, reason);
            break;
        case Event::Stop:
            if (boundary(phase))
                return Decision::transition(Phase::Stopping, reason);
            break;
        case Event::StopResult:
            if (phase == Phase::Stopping)
                return Decision::transition(Phase::Parked, reason);
            break;
        case Event::SampleDue:
            if (boundary(phase))
                return Decision::transition(Phase::Sampling, reason);
            break;
        case Event::SampleInvalid:
        case Event::Unavailable:
            if (phase == Phase::Sampling)
                return Decision::transition(Phase::Idle, reason);
            break;
        case Event::BindingLost:
            if (boundary(phase) || phase == Phase::Sampling)
                return Decision::unchanged(reason);
            break;
        case Event::Apply:
        case Event::Kick:
            if (phase == Phase::Sampling)
                return Decision::transition(event == Event::Kick ? Phase::KickPending : Phase::Applying, reason);
            break;
        case Event::KickResult:
            if (phase == Phase::KickPending)
                return Decision::transition(reason == Reason::Accepted ? Phase::Kicking : Phase::Idle, reason);
            break;
        case Event::DutyResult:
            if (phase == Phase::Applying || phase == Phase::Kicking)
                return Decision::transition(Phase::Idle, reason);
            break;
        }
        return Decision::reject(Reason::WrongPhase);
    }

    bool dispatch(Event event, uint32_t now, Reason reason = Reason::Accepted)
    {
        const auto outcome = machine_.dispatch(event, now, [reason](Phase phase, Event input) {
            return rule(phase, input, reason);
        });
        return outcome == fw::fsm::Outcome::Changed || outcome == fw::fsm::Outcome::Unchanged;
    }

    fw::fsm::Machine<Phase, Event, Reason> machine_{Phase::Idle, Event::Init, Reason::Initial, 0};
    FanOutput output_{};
    float pendingTemperature_ = 0.0F;
    uint32_t lastRead_ = 0;
    uint8_t pendingDuty_ = 0;
    bool hasSampleTime_ = false;
};

} // namespace fw::sensor
#endif
