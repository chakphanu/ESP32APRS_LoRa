#include "core.h"

namespace fw::sensor {
namespace {

static_assert(SENSOR_NUMBER > 0 && SENSOR_NUMBER <= 16, "Row masks must cover every sensor");
constexpr uint16_t allRows = (uint32_t(1) << SENSOR_NUMBER) - 1;

bool validMask(uint16_t mask)
{
    return (mask & ~allRows) == 0;
}

bool validRow(int row)
{
    return row >= 0 && row < SENSOR_NUMBER;
}

// Call only for a checked row.
uint16_t rowBit(int row)
{
    return uint16_t(1) << row;
}

bool pending(WorkerPhase phase)
{
    return phase == WorkerPhase::InitPending || phase == WorkerPhase::ReadPending;
}

} // namespace

WorkerSnapshot SensorCore::snapshot() const
{
    const auto state = machine_.snapshot();
    return {state.state, mode_, attempted_, generation_, state.sinceMs, state.reason, state.lastOutcome,
            state.lastEvent, state.retryCount};
}

bool SensorCore::coldIncomplete(WorkerPhase phase) const
{
    return mode_ == InitMode::Cold && phase != WorkerPhase::Ready;
}

SensorCore::Decision SensorCore::rule(WorkerPhase phase, WorkerEvent event, WorkerReason reason) const
{
    using Phase = WorkerPhase;
    switch (event)
    {
    case WorkerEvent::Start:
        if (!pending(phase))
            return Decision::transition(Phase::Boot, reason);
        break;
    case WorkerEvent::SetupComplete:
        if (phase == Phase::Boot)
            return Decision::transition(Phase::AwaitInputs, reason);
        break;
    case WorkerEvent::BeginInit:
        if (phase == Phase::AwaitInputs || phase == Phase::Initializing || phase == Phase::Ready)
            return Decision::transition(Phase::Initializing, reason);
        break;
    case WorkerEvent::IssueInit:
        if (phase == Phase::Initializing)
            return Decision::transition(Phase::InitPending, reason);
        break;
    case WorkerEvent::FinishInit:
        if (phase == Phase::InitPending)
            return Decision::transition(Phase::Initializing, reason);
        break;
    case WorkerEvent::CompleteInit:
        if (phase == Phase::Initializing && (enabled_ & ~attempted_) == 0)
            return Decision::transition(Phase::Ready, reason);
        break;
    case WorkerEvent::IssueRead:
        if (phase == Phase::Ready)
            return Decision::transition(Phase::ReadPending, reason);
        break;
    case WorkerEvent::FinishRead:
        if (phase == Phase::ReadPending)
            return Decision::transition(Phase::Ready, reason);
        break;
    case WorkerEvent::Cancel:
        if (phase == Phase::InitPending)
            return Decision::transition(Phase::Initializing, reason);
        if (phase == Phase::ReadPending && resolved_ == 0)
            return Decision::transition(Phase::Ready, reason);
        break;
    case WorkerEvent::Park:
        if (!pending(phase) && phase != Phase::Parked)
            return Decision::transition(Phase::Parked, reason);
        break;
    case WorkerEvent::CancelPark:
        if (phase == Phase::Parked)
            return Decision::transition(parkedPhase_, reason);
        break;
    case WorkerEvent::Wake:
        if (phase == Phase::Parked)
            return Decision::transition(coldIncomplete(parkedPhase_) ? Phase::Boot : Phase::AwaitInputs,
                                        reason);
        break;
    }
    return Decision::reject(WorkerReason::WrongPhase);
}

bool SensorCore::dispatch(WorkerEvent event, uint32_t nowMs, WorkerReason reason)
{
    const auto outcome = machine_.dispatch(event, nowMs, [this, reason](WorkerPhase phase, WorkerEvent input) {
        return rule(phase, input, reason);
    });
    return outcome == fw::fsm::Outcome::Changed || outcome == fw::fsm::Outcome::Unchanged;
}

bool SensorCore::start(uint32_t nowMs)
{
    if (!dispatch(WorkerEvent::Start, nowMs))
        return false;
    ++generation_;
    attempted_ = 0;
    mode_ = InitMode::Cold;
    return true;
}

bool SensorCore::fixedSetupComplete(uint32_t nowMs)
{
    return dispatch(WorkerEvent::SetupComplete, nowMs);
}

InputsOutcome SensorCore::acceptInputs(uint16_t enabled, bool changed, bool fullReset,
                                       uint16_t identity, uint16_t preserveRain, uint32_t nowMs)
{
    const auto phase = machine_.state();
    if (phase != WorkerPhase::AwaitInputs && phase != WorkerPhase::Initializing &&
        phase != WorkerPhase::Ready)
        return InputsOutcome::Rejected;
    if (!validMask(enabled) || !validMask(identity) || (preserveRain & ~identity) != 0)
        return InputsOutcome::Rejected;

    const bool beginInit = fullReset || phase == WorkerPhase::AwaitInputs;
    if (beginInit && !dispatch(WorkerEvent::BeginInit, nowMs))
        return InputsOutcome::Rejected;

    if (changed || fullReset || enabled != enabled_ || identity != 0)
        ++generation_;
    enabled_ = enabled;
    if (identity != 0)
        resetChangedRows(rows_, identity, preserveRain, nowMs);

    if (beginInit)
    {
        if (fullReset && !coldIncomplete(phase))
            mode_ = InitMode::Full;
        attempted_ = 0;
        return InputsOutcome::BeginInit;
    }
    return InputsOutcome::Accepted;
}

bool SensorCore::needsInit(int row) const
{
    return machine_.state() == WorkerPhase::Initializing && validRow(row) &&
           (enabled_ & ~attempted_ & rowBit(row)) != 0;
}

void SensorCore::issue(RequestKind kind, int trigger, uint16_t targets, Ticket &ticket)
{
    // This serial is never reset by configuration or task recreation. An
    // unsigned wrap is far outside the lifetime of a synchronous request.
    ++pending_.sequence;
    pending_.generation = generation_;
    pending_.targets = targets;
    pending_.kind = kind;
    pending_.trigger = static_cast<uint8_t>(trigger);
    resolved_ = 0;
    applied_ = 0;
    averaged_ = 0;
    invalidated_ = 0;
    ticket = pending_;
}

bool SensorCore::issueInit(int row, uint32_t nowMs, Ticket &ticket)
{
    if (!needsInit(row) || !dispatch(WorkerEvent::IssueInit, nowMs))
        return false;
    issue(RequestKind::Init, row, rowBit(row), ticket);
    return true;
}

bool SensorCore::matches(const Ticket &ticket, RequestKind kind) const
{
    const auto phase = kind == RequestKind::Init ? WorkerPhase::InitPending : WorkerPhase::ReadPending;
    return machine_.state() == phase && ticket.kind == kind && pending_.kind == kind &&
           ticket.sequence == pending_.sequence && ticket.generation == pending_.generation &&
           ticket.trigger == pending_.trigger && ticket.targets == pending_.targets;
}

bool SensorCore::finishInit(const Ticket &ticket, InitOutcome outcome, uint32_t nowMs)
{
    if (!matches(ticket, RequestKind::Init))
        return false;
    WorkerReason reason;
    switch (outcome)
    {
    case InitOutcome::Succeeded: reason = WorkerReason::InitSucceeded; break;
    case InitOutcome::Failed: reason = WorkerReason::InitFailed; break;
    case InitOutcome::Attempted: reason = WorkerReason::InitAttempted; break;
    default: return false;
    }
    if (!dispatch(WorkerEvent::FinishInit, nowMs, reason))
        return false;
    attempted_ |= rowBit(ticket.trigger);
    return true;
}

bool SensorCore::completeInit(uint32_t nowMs)
{
    return dispatch(WorkerEvent::CompleteInit, nowMs);
}

bool SensorCore::due(int row, uint32_t scanMs) const
{
    return machine_.state() == WorkerPhase::Ready && validRow(row) &&
           (enabled_ & rowBit(row)) != 0 && isDue(rows_[row], scanMs);
}

bool SensorCore::issueRead(int trigger, uint32_t scanMs, uint16_t targets, uint32_t nowMs,
                           Ticket &ticket)
{
    if (!validMask(targets) || !due(trigger, scanMs) || !dispatch(WorkerEvent::IssueRead, nowMs))
        return false;
    issue(RequestKind::Read, trigger, targets, ticket);
    return true;
}

bool SensorCore::canApply(const Ticket &ticket, int row) const
{
    if (!matches(ticket, RequestKind::Read) || !validRow(row))
        return false;
    const auto bit = rowBit(row);
    return (pending_.targets & bit) && !(resolved_ & bit);
}

bool SensorCore::apply(const Ticket &ticket, int row, uint16_t sampleSeconds, uint16_t averageSeconds,
                       const float (&coefficients)[3], ReadingMode mode, double raw, uint32_t nowMs, bool atLimit)
{
    if (!canApply(ticket, row))
        return false;
    if (mode != ReadingMode::Replace && mode != ReadingMode::Accumulate)
        return false;
    const auto bit = rowBit(row);
    const uint32_t previousAverage = rows_[row].timeAvg;
    applyReading(rows_[row], sampleSeconds, averageSeconds, coefficients, mode, raw, nowMs);
    rows_[row].atLimit = atLimit;
    if (uint32_t(rows_[row].timeAvg) != previousAverage)
        averaged_ |= bit;
    applied_ |= bit;
    resolved_ |= bit;
    return true;
}

bool SensorCore::fail(const Ticket &ticket, int row, uint32_t nowMs, uint16_t retryDue)
{
    if (!canApply(ticket, row) ||
        !validMask(retryDue) || (retryDue & ~enabled_))
        return false;
    const auto bit = rowBit(row);
    fw::sensor::finishRead(rows_[row], 0, false, nowMs);
    resolved_ |= bit;
    retryDue &= ~pending_.targets;
    for (int i = 0; retryDue; ++i, retryDue >>= 1) {
        if ((retryDue & 1) && isDue(rows_[i], nowMs))
            fw::sensor::finishRead(rows_[i], 0, false, nowMs);
    }
    return true;
}

bool SensorCore::invalidate(const Ticket &ticket, int row, uint32_t nowMs)
{
    if (!canApply(ticket, row))
        return false;
    resetRow(rows_[row], false, nowMs);
    invalidated_ |= rowBit(row);
    // Replaces the deadline of the reset with the normal retry.
    return fail(ticket, row, nowMs);
}

bool SensorCore::finishRead(const Ticket &ticket, uint16_t sampleSeconds, bool success, uint32_t nowMs,
                            ReadChanges *changes)
{
    if (!matches(ticket, RequestKind::Read))
        return false;
    // Several drivers report the transfer. A trigger that failed is retried like any failed read.
    if (resolved_ & ~applied_ & rowBit(ticket.trigger))
        success = false;
    if (!dispatch(WorkerEvent::FinishRead, nowMs, success ? WorkerReason::ReadSucceeded : WorkerReason::ReadFailed))
        return false;
    fw::sensor::finishRead(rows_[ticket.trigger], sampleSeconds, success, nowMs);
    if (changes) {
        *changes = {applied_, uint16_t(resolved_ & ~applied_), averaged_, invalidated_};
        for (int row = 0; row < SENSOR_NUMBER; ++row)
            if (rows_[row].missing)
                changes->missing |= rowBit(row);
    }
    return true;
}

bool SensorCore::cancel(const Ticket &ticket, uint32_t nowMs)
{
    if (matches(ticket, RequestKind::Init))
        return dispatch(WorkerEvent::Cancel, nowMs);
    if (matches(ticket, RequestKind::Read) && resolved_ == 0)
        return dispatch(WorkerEvent::Cancel, nowMs);
    return false;
}

bool SensorCore::park(uint32_t nowMs)
{
    const auto phase = machine_.state();
    if (!dispatch(WorkerEvent::Park, nowMs))
        return false;
    parkedPhase_ = phase;
    return true;
}

bool SensorCore::cancelPark(uint32_t nowMs)
{
    return dispatch(WorkerEvent::CancelPark, nowMs);
}

bool SensorCore::wake(uint32_t nowMs)
{
    if (!dispatch(WorkerEvent::Wake, nowMs))
        return false;
    ++generation_;
    attempted_ = 0;
    mode_ = machine_.state() == WorkerPhase::Boot ? InitMode::Cold : InitMode::Warm;
    return true;
}

} // namespace fw::sensor
