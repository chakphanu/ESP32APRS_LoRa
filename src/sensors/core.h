#pragma once

#include "core/fsm.h"
#include "rows.h"

namespace fw::sensor {

enum class WorkerPhase : uint8_t {
    Boot, AwaitInputs, Initializing, InitPending, Ready, ReadPending, Parked
};

enum class InitMode : uint8_t { Cold, Full, Warm };
enum class InitOutcome : uint8_t { Succeeded, Failed, Attempted };
enum class InputsOutcome : uint8_t { Rejected, Accepted, BeginInit };
enum class RequestKind : uint8_t { Init, Read };

struct Ticket {
    uint64_t sequence = 0;
    uint32_t generation = 0;
    uint16_t targets = 0;
    RequestKind kind = RequestKind::Init;
    uint8_t trigger = 0;
};

// Only a successfully finished ticket can return these masks.
struct ReadChanges {
    uint16_t applied = 0;
    uint16_t failed = 0; // Explicitly failed recipients, independent of trigger result.
    uint16_t averaged = 0;
    uint16_t invalidated = 0; // The failed recipients that lost their measurement.
    uint16_t missing = 0;     // Rows with an overdue measurement, see SensorData.
};

enum class WorkerEvent : uint8_t {
    Start, SetupComplete, BeginInit, IssueInit, FinishInit, CompleteInit,
    IssueRead, FinishRead, Cancel, Park, CancelPark, Wake
};

enum class WorkerReason : uint8_t {
    Accepted, WrongPhase, InitSucceeded, InitFailed, InitAttempted, ReadSucceeded, ReadFailed
};

struct WorkerSnapshot {
    WorkerPhase phase;
    InitMode mode;
    uint16_t attempted;
    uint32_t generation;
    uint32_t sinceMs;
    WorkerReason reason;
    fw::fsm::Outcome outcome;
    WorkerEvent lastEvent;
    uint16_t retryCount;
};

// The worker owns dispatch and the runtime rows. Read state and snapshots
// only under the same ownership. Tickets are scoped to this instance.
// Keep the same core across worker recreation to preserve serials.
class SensorCore {
public:
    explicit constexpr SensorCore(SensorData (&rows)[SENSOR_NUMBER]) : rows_(rows) {}

    WorkerPhase phase() const { return machine_.state(); }
    InitMode initMode() const { return mode_; }
    WorkerSnapshot snapshot() const;

    // Called by the new owner after the previous worker has stopped.
    bool start(uint32_t nowMs);
    bool fixedSetupComplete(uint32_t nowMs);

    // Accept a complete input snapshot at a transaction boundary. BeginInit
    // directs the adapter to invalidate/reset runtime before issuing any init.
    // The adapter preserves the existing per-row clock reads during that reset.
    InputsOutcome acceptInputs(uint16_t enabled, bool changed, bool fullReset,
                               uint16_t identity, uint16_t preserveRain, uint32_t nowMs);

    bool needsInit(int row) const;
    bool issueInit(int row, uint32_t nowMs, Ticket &ticket);
    bool finishInit(const Ticket &ticket, InitOutcome outcome, uint32_t nowMs);
    bool completeInit(uint32_t nowMs);

    bool due(int row, uint32_t scanMs) const;
    bool issueRead(int trigger, uint32_t scanMs, uint16_t targets, uint32_t nowMs, Ticket &ticket);
    // Check the active request and resolution before a driver changes ownership.
    bool canApply(const Ticket &ticket, int row) const;
    bool apply(const Ticket &ticket, int row, uint16_t sampleSeconds, uint16_t averageSeconds,
               const float (&coefficients)[3], ReadingMode mode, double raw, uint32_t nowMs, bool atLimit = false);
    // Schedule a recipient retry without changing its last measurement.
    // The trigger's final deadline is still set at transaction completion.
    // Defer other due triggers of the same unavailable source without
    // authorizing them as recipients of the current measurement.
    bool fail(const Ticket &ticket, int row, uint32_t nowMs, uint16_t retryDue = 0);
    // Fail a recipient whose source answered that it has no current value.
    // The row becomes invalid and drops its sample, average and window.
    bool invalidate(const Ticket &ticket, int row, uint32_t nowMs);
    bool finishRead(const Ticket &ticket, uint16_t sampleSeconds, bool success, uint32_t nowMs,
                    ReadChanges *changes = nullptr);

    // Cancel only before starting I/O. A partially applied read must finish.
    bool cancel(const Ticket &ticket, uint32_t nowMs);
    // The lifecycle handoff remains the authority for park/stop ownership.
    bool park(uint32_t nowMs);
    bool cancelPark(uint32_t nowMs);
    bool wake(uint32_t nowMs);

private:
    using Decision = fw::fsm::Decision<WorkerPhase, WorkerReason>;
    Decision rule(WorkerPhase phase, WorkerEvent event, WorkerReason reason) const;
    bool dispatch(WorkerEvent event, uint32_t nowMs, WorkerReason reason = WorkerReason::Accepted);
    bool matches(const Ticket &ticket, RequestKind kind) const;
    void issue(RequestKind kind, int trigger, uint16_t targets, Ticket &ticket);
    bool coldIncomplete(WorkerPhase phase) const;

    SensorData (&rows_)[SENSOR_NUMBER];
    fw::fsm::Machine<WorkerPhase, WorkerEvent, WorkerReason> machine_{
        WorkerPhase::Boot, WorkerEvent::Start, WorkerReason::Accepted, 0};
    Ticket pending_{};
    uint32_t generation_ = 0;
    uint16_t enabled_ = 0;
    uint16_t attempted_ = 0;
    uint16_t resolved_ = 0;
    uint16_t applied_ = 0;
    uint16_t averaged_ = 0;
    uint16_t invalidated_ = 0;
    InitMode mode_ = InitMode::Cold;
    WorkerPhase parkedPhase_ = WorkerPhase::Boot;
};

} // namespace fw::sensor
