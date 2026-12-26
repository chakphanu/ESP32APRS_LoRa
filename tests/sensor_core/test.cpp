#include "core.h"

#include <cassert>
#include <cstdio>
#include <limits>

using namespace fw::sensor;

namespace {

constexpr uint16_t bit(int index)
{
    return uint16_t(1) << index;
}

constexpr uint16_t allRows = (1u << SENSOR_NUMBER) - 1;
constexpr float linear[3] = {0, 1, 0};
constexpr float calibrated[3] = {1, 2, 3};

bool sameSnapshot(const WorkerSnapshot &a, const WorkerSnapshot &b)
{
    return a.phase == b.phase && a.mode == b.mode && a.attempted == b.attempted &&
           a.generation == b.generation && a.sinceMs == b.sinceMs && a.reason == b.reason &&
           a.outcome == b.outcome && a.lastEvent == b.lastEvent && a.retryCount == b.retryCount;
}

bool sameRow(const SensorData &a, const SensorData &b)
{
    return a.visable == b.visable && a.sample == b.sample && a.average == b.average &&
           a.sum == b.sum && a.counter == b.counter && a.timeSample == b.timeSample &&
           a.timeAvg == b.timeAvg && a.timeTick == b.timeTick;
}

struct Fixture
{
    SensorData rows[SENSOR_NUMBER]{};
    SensorCore core{rows};

    void resetAndBegin(uint32_t nowMs)
    {
        const auto snapshot = core.snapshot();
        assert(snapshot.phase == WorkerPhase::Initializing);
        invalidateRows(rows);
        if (snapshot.mode != InitMode::Warm)
        {
            for (auto &row : rows)
                resetRow(row, true, nowMs++);
        }
    }

    void startup(uint16_t mask, uint32_t now = 100)
    {
        assert(core.start(now));
        assert(core.snapshot().phase == WorkerPhase::Boot);
        assert(core.fixedSetupComplete(now + 1));
        assert(core.snapshot().phase == WorkerPhase::AwaitInputs);
        assert(core.acceptInputs(mask, true, false, 0, 0, now + 3) == InputsOutcome::BeginInit);
        resetAndBegin(now + 4);
    }

    void complete(uint32_t now = 150)
    {
        for (int i = 0; i < SENSOR_NUMBER; ++i)
        {
            if (core.needsInit(i))
            {
                Ticket ticket;
                assert(core.issueInit(i, now, ticket));
                assert(core.finishInit(ticket, InitOutcome::Attempted, now + 1));
            }
        }
        assert(core.completeInit(now + 2));
        assert(core.snapshot().phase == WorkerPhase::Ready);
    }

    void ready(uint16_t mask)
    {
        startup(mask);
        complete();
    }
};

void initialization()
{
    Fixture f;
    Ticket ticket;
    assert(!f.core.issueInit(0, 0, ticket));
    assert(!f.core.completeInit(0));
    f.startup(bit(0) | bit(3));
    assert(f.rows[0].timeTick == 10104 && f.rows[9].timeTick == 10113);
    const auto initializing = f.core.snapshot();
    assert(!f.core.completeInit(120));
    const auto incomplete = f.core.snapshot();
    assert(incomplete.phase == WorkerPhase::Initializing);
    assert(incomplete.lastEvent == WorkerEvent::CompleteInit);
    assert(incomplete.outcome == fw::fsm::Outcome::Rejected);
    assert(incomplete.sinceMs == initializing.sinceMs);
    assert(incomplete.retryCount == initializing.retryCount);
    assert(!f.core.needsInit(-1) && !f.core.needsInit(SENSOR_NUMBER));
    assert(!f.core.issueInit(1, 120, ticket));
    assert(!f.core.issueInit(-1, 120, ticket));
    assert(!f.core.issueInit(SENSOR_NUMBER, 120, ticket));
    assert(f.core.issueInit(0, 120, ticket));
    assert(f.core.snapshot().phase == WorkerPhase::InitPending);
    assert(!f.core.issueRead(3, 10108, bit(3), 121, ticket));
    assert(!f.core.issueInit(3, 121, ticket));
    assert(f.core.acceptInputs(0, true, true, 0, 0, 121) == InputsOutcome::Rejected);
    assert(!f.core.park(121));
    const auto pendingInit = f.core.snapshot();
    assert(!f.core.finishInit(ticket, static_cast<InitOutcome>(99), 121));
    assert(sameSnapshot(pendingInit, f.core.snapshot()));
    assert(f.core.cancel(ticket, 122));
    assert(f.core.needsInit(0));
    assert(f.core.snapshot().lastEvent == WorkerEvent::Cancel);
    assert(f.core.snapshot().sinceMs == 122);
    assert(f.core.snapshot().retryCount == 0);
    Ticket retry;
    assert(f.core.issueInit(0, 123, retry));
    assert(retry.sequence != ticket.sequence);
    const auto pendingRetry = f.core.snapshot();
    assert(!f.core.finishInit(ticket, InitOutcome::Succeeded, 124));
    assert(sameSnapshot(pendingRetry, f.core.snapshot()));
    assert(f.core.finishInit(retry, InitOutcome::Failed, 124));
    const auto failedInit = f.core.snapshot();
    assert(failedInit.reason == WorkerReason::InitFailed);
    assert(failedInit.lastEvent == WorkerEvent::FinishInit);
    assert(failedInit.sinceMs == 124);
    assert(failedInit.retryCount == 0);
    assert(!f.core.finishInit(retry, InitOutcome::Failed, 125));
    assert(sameSnapshot(failedInit, f.core.snapshot()));
    assert(f.core.snapshot().attempted == bit(0));
    assert(!f.core.needsInit(0));

    // A refresh that cannot obtain the settings leaves progress untouched.
    // A later refresh may enable an earlier row and change a previously
    // attempted row. The attempted mask remains part of this scan.
    assert(f.core.acceptInputs(bit(0) | bit(1) | bit(3), true, false,
                               bit(0), 0, 126) != InputsOutcome::Rejected);
    assert(f.core.snapshot().attempted == bit(0));
    assert(f.rows[0].timeTick == 10126);
    assert(f.core.needsInit(1));
    assert(f.core.issueInit(1, 127, ticket));
    assert(f.core.finishInit(ticket, InitOutcome::Succeeded, 128));
    assert(!f.core.completeInit(129));
    assert(f.core.issueInit(3, 130, ticket));
    assert(f.core.finishInit(ticket, InitOutcome::Attempted, 131));
    assert(f.core.completeInit(132));
    assert(f.core.snapshot().mode == InitMode::Cold);
    assert(f.core.snapshot().phase == WorkerPhase::Ready);
    assert(!f.core.completeInit(133));
}

void reading()
{
    Fixture f;
    f.ready(bit(0) | bit(1));
    constexpr uint32_t scan = 10105;
    assert(!f.core.due(0, scan - 1));
    assert(f.core.due(0, scan));
    assert(!f.core.due(1, scan));
    assert(!f.core.due(2, scan + 100));
    assert(!f.core.due(-1, scan));
    assert(!f.core.due(10, scan));

    Ticket ticket;
    assert(!f.core.issueRead(-1, scan, 0, scan, ticket));
    assert(!f.core.issueRead(10, scan, 0, scan, ticket));
    assert(!f.core.issueRead(1, scan, 0, scan, ticket));
    assert(!f.core.issueRead(2, scan, allRows, scan, ticket));
    assert(!f.core.issueRead(0, scan, 1u << SENSOR_NUMBER, scan, ticket));
    assert(f.core.issueRead(0, scan, bit(1) | bit(2), scan, ticket));
    assert(f.core.snapshot().phase == WorkerPhase::ReadPending);
    assert(!f.core.issueRead(0, scan, 0, scan, ticket));
    assert(f.core.acceptInputs(0, true, true, 0, 0, scan) == InputsOutcome::Rejected);
    assert(!f.core.start(scan));
    assert(!f.core.park(scan));
    assert(!f.core.completeInit(scan));
    const auto gen = ticket.generation;
    const auto row = f.rows[1];
    const auto pendingRead = f.core.snapshot();
    Ticket wrong = ticket;
    ++wrong.generation;
    assert(!f.core.apply(wrong, 1, 1, 2, linear, ReadingMode::Replace, 5, scan));
    wrong = ticket;
    ++wrong.sequence;
    assert(!f.core.apply(wrong, 1, 1, 2, linear, ReadingMode::Replace, 5, scan));
    wrong = ticket;
    wrong.kind = RequestKind::Init;
    assert(!f.core.apply(wrong, 1, 1, 2, linear, ReadingMode::Replace, 5, scan));
    assert(!f.core.finishInit(ticket, InitOutcome::Succeeded, scan));
    wrong = ticket;
    wrong.trigger = 1;
    assert(!f.core.apply(wrong, 1, 1, 2, linear, ReadingMode::Replace, 5, scan));
    wrong = ticket;
    wrong.targets = bit(1);
    assert(!f.core.finishRead(wrong, 1, false, scan));
    assert(!f.core.apply(ticket, 0, 1, 2, linear, ReadingMode::Replace, 5, scan));
    assert(!f.core.apply(ticket, -1, 1, 2, linear, ReadingMode::Replace, 5, scan));
    assert(!f.core.apply(ticket, 10, 1, 2, linear, ReadingMode::Replace, 5, scan));
    assert(!f.core.apply(ticket, 1, 1, 2, linear, static_cast<ReadingMode>(99), 5, scan));
    assert(sameRow(row, f.rows[1]));
    assert(sameSnapshot(pendingRead, f.core.snapshot()));

    // The target need not be enabled or due, and need not include the trigger.
    assert(f.core.apply(ticket, 1, 2, 5, calibrated, ReadingMode::Replace, 3, scan));
    assert(f.rows[1].sample == 18 && f.rows[1].average == 18);
    assert(f.rows[1].timeTick == scan + 2000);
    assert(f.rows[1].timeAvg == scan && f.rows[1].timeSample == scan);
    assert(!f.core.apply(ticket, 1, 2, 5, calibrated, ReadingMode::Replace, 4, scan + 1));
    assert(!f.core.cancel(ticket, scan + 1));
    assert(f.rows[1].sample == 18 && f.rows[1].timeSample == scan);
    assert(f.core.apply(ticket, 2, 4, 1, linear, ReadingMode::Accumulate, 7, scan + 1));
    assert(f.rows[2].sample == 7 && f.rows[2].average == 7);
    ReadChanges changes;
    assert(f.core.finishRead(ticket, 1, false, scan + 2, &changes));
    assert(changes.applied == (bit(1) | bit(2)) && changes.failed == 0 &&
           changes.averaged == changes.applied);
    assert(f.core.snapshot().phase == WorkerPhase::Ready);
    assert(f.rows[0].timeTick == scan + 2 + 30000);
    assert(!f.core.due(1, scan));
    const auto finished = f.core.snapshot();
    assert(finished.reason == WorkerReason::ReadFailed);
    assert(finished.lastEvent == WorkerEvent::FinishRead);
    assert(finished.sinceMs == scan + 2);
    assert(finished.retryCount == 0);
    assert(!f.core.finishRead(ticket, 0, true, scan + 20, &changes));
    assert(changes.applied == (bit(1) | bit(2)) && changes.failed == 0 &&
           changes.averaged == changes.applied);
    assert(sameSnapshot(finished, f.core.snapshot()));
    assert(!f.core.apply(ticket, 1, 1, 1, linear, ReadingMode::Replace, 1, scan + 20));

    assert(f.core.issueRead(1, scan + 2001, 0, scan + 2003, ticket));
    assert(ticket.generation == gen);
    const auto saved = ticket;
    assert(f.core.cancel(ticket, scan + 2004));
    assert(f.rows[1].timeTick == scan + 2000);
    assert(f.core.issueRead(1, scan + 2001, 0, scan + 2005, ticket));
    assert(ticket.sequence != saved.sequence);
    assert(!f.core.finishRead(saved, 1, true, scan + 2005));
    assert(f.core.finishRead(ticket, 9, true, scan + 2010, &changes));
    assert(changes.applied == 0 && changes.failed == 0 && changes.averaged == 0);
    assert(f.rows[1].timeTick == scan + 11010);
    assert(f.rows[1].timeSample == scan);
}

void failedRows()
{
    Fixture f;
    f.ready(bit(0) | bit(1) | bit(2));
    constexpr uint32_t scan = 12000;
    const SensorData old = {15, 19, 21, 3, 9000, 8000, 11000, 0, true};
    f.rows[0] = f.rows[1] = f.rows[2] = old;
    Ticket ticket;
    assert(f.core.issueRead(0, scan, bit(0) | bit(1) | bit(2), scan, ticket));
    const auto pending = f.core.snapshot();
    Ticket wrong = ticket;
    ++wrong.sequence;
    assert(!f.core.fail(wrong, 0, scan));
    wrong = ticket;
    ++wrong.generation;
    assert(!f.core.fail(wrong, 0, scan));
    wrong = ticket;
    wrong.kind = RequestKind::Init;
    assert(!f.core.fail(wrong, 0, scan));
    wrong = ticket;
    wrong.trigger = 1;
    assert(!f.core.fail(wrong, 0, scan));
    wrong = ticket;
    wrong.targets = bit(0);
    assert(!f.core.fail(wrong, 0, scan));
    assert(!f.core.fail(ticket, -1, scan));
    assert(!f.core.fail(ticket, SENSOR_NUMBER, scan));
    assert(!f.core.fail(ticket, 3, scan));
    assert(sameRow(f.rows[0], old) && sameSnapshot(pending, f.core.snapshot()));

    assert(f.core.fail(ticket, 1, scan + 1));
    auto expected = old;
    expected.timeTick = scan + 30001;
    assert(sameRow(f.rows[1], expected));
    assert(!f.core.fail(ticket, 1, scan + 2));
    assert(!f.core.apply(ticket, 1, 1, 60, linear, ReadingMode::Replace, 50, scan + 2));
    assert(!f.core.cancel(ticket, scan + 2));
    assert(sameRow(f.rows[1], expected) && sameSnapshot(pending, f.core.snapshot()));
    assert(f.core.apply(ticket, 2, 2, 60, linear, ReadingMode::Replace, 50, scan + 3));
    const auto measured = f.rows[2];
    assert(!f.core.fail(ticket, 2, scan + 4));
    assert(sameRow(f.rows[2], measured));
    assert(f.core.apply(ticket, 0, 1, 60, linear, ReadingMode::Replace, 20, scan + 5));
    ReadChanges changes;
    assert(f.core.finishRead(ticket, 1, true, scan + 6, &changes));
    assert(changes.applied == (bit(0) | bit(2)) && changes.failed == bit(1) &&
           changes.averaged == 0);
    assert(f.rows[0].timeTick == scan + 1006);
    assert(f.rows[2].timeTick == scan + 2003);
    assert(sameRow(f.rows[1], expected));
    assert(!f.core.fail(ticket, 0, scan + 7));

    const auto stale = ticket;
    assert(f.core.issueRead(0, scan + 2005, bit(0) | bit(2), scan + 2005, ticket));
    assert(!f.core.fail(stale, 0, scan + 2005));
    const auto oldTrigger = f.rows[0];
    assert(f.core.fail(ticket, 0, scan + 2006));
    auto expectedTrigger = oldTrigger;
    expectedTrigger.timeTick = scan + 32006;
    assert(sameRow(f.rows[0], expectedTrigger));
    assert(f.core.apply(ticket, 2, 2, 60, linear, ReadingMode::Replace, 4, scan + 2007));
    assert(f.core.finishRead(ticket, 1, false, scan + 2010, &changes));
    assert(changes.applied == bit(2) && changes.failed == bit(0) && changes.averaged == 0);
    expectedTrigger.timeTick = scan + 32010;
    assert(sameRow(f.rows[0], expectedTrigger));
    assert(f.rows[2].timeTick == scan + 4007);
    assert(!f.core.due(1, scan + 30001));
    assert(f.core.due(1, scan + 30002));
    assert(f.core.issueRead(1, scan + 30002, bit(1), scan + 30002, ticket));
    assert(f.core.apply(ticket, 1, 1, 60, linear, ReadingMode::Replace, 60, scan + 30003));
    assert(f.core.finishRead(ticket, 1, true, scan + 30004));
    assert(f.rows[1].timeTick == scan + 31004);
}

void invalidatedRows()
{
    Fixture f;
    f.ready(bit(0) | bit(1) | bit(2));
    constexpr uint32_t scan = 12000;
    const SensorData old = {15, 19, 21, 3, 9000, 8000, 11000, 0, true};
    f.rows[0] = f.rows[1] = f.rows[2] = f.rows[3] = old;
    Ticket ticket;
    assert(f.core.issueRead(0, scan, bit(0) | bit(1) | bit(2), scan, ticket));
    Ticket wrong = ticket;
    ++wrong.sequence;
    assert(!f.core.invalidate(wrong, 0, scan));
    assert(!f.core.invalidate(ticket, -1, scan));
    assert(!f.core.invalidate(ticket, SENSOR_NUMBER, scan));
    assert(!f.core.invalidate(ticket, 3, scan));
    assert(sameRow(f.rows[0], old) && sameRow(f.rows[3], old));

    // Only the invalidated row loses its measurement. A plain failure keeps it.
    assert(f.core.invalidate(ticket, 1, scan + 1));
    SensorData empty{};
    empty.timeTick = scan + 30001;
    assert(sameRow(f.rows[1], empty));
    assert(!f.core.invalidate(ticket, 1, scan + 2) && !f.core.fail(ticket, 1, scan + 2));
    assert(!f.core.apply(ticket, 1, 1, 60, linear, ReadingMode::Replace, 50, scan + 2));
    assert(!f.core.cancel(ticket, scan + 2));
    assert(f.core.fail(ticket, 2, scan + 3));
    assert(f.rows[2].visable && f.rows[2].sample == 15 && f.rows[2].average == 19);
    assert(f.core.apply(ticket, 0, 1, 60, linear, ReadingMode::Replace, 20, scan + 4));
    assert(!f.core.invalidate(ticket, 0, scan + 5));
    ReadChanges changes;
    assert(f.core.finishRead(ticket, 1, true, scan + 6, &changes));
    assert(changes.applied == bit(0) && changes.failed == (bit(1) | bit(2)) &&
           changes.invalidated == bit(1));
    assert(sameRow(f.rows[3], old));

    // The next request starts with an empty mask and a new average window.
    assert(f.core.issueRead(1, scan + 30002, bit(1), scan + 30002, ticket));
    assert(f.core.apply(ticket, 1, 1, 10, linear, ReadingMode::Replace, 4, scan + 30002));
    assert(f.core.finishRead(ticket, 1, true, scan + 30003, &changes));
    assert(changes.invalidated == 0 && changes.averaged == bit(1));
    assert(f.rows[1].visable && f.rows[1].sample == 4 && f.rows[1].average == 4);
}

void coupledRetries()
{
    Fixture f;
    f.ready(bit(0) | bit(1) | bit(2) | bit(3));
    constexpr uint32_t now = 12000;
    f.rows[2].timeTick = 50000;
    const auto later = f.rows[2];
    const auto independent = f.rows[3];
    Ticket read;
    assert(f.core.issueRead(1, now, bit(0), now, read));
    Ticket stale = read;
    ++stale.generation;
    assert(f.core.canApply(read, 0) && !f.core.canApply(stale, 0));
    assert(!f.core.canApply(read, -1) && !f.core.canApply(read, SENSOR_NUMBER));
    assert(!f.core.canApply(read, 1));
    assert(!f.core.fail(stale, 0, now, bit(0) | bit(1)));
    assert(!f.core.fail(read, 0, now, bit(4)));
    assert(!f.core.fail(read, 0, now, UINT16_MAX));
    assert(f.core.fail(read, 0, now, bit(0) | bit(1) | bit(2)));
    assert(!f.core.canApply(read, 0));
    assert(!f.core.apply(read, 1, 1, 60, linear, ReadingMode::Replace, 1, now));
    assert(!f.core.fail(read, 0, now + 1, bit(3)));
    assert(f.core.finishRead(read, 1, false, now + 2));
    assert(f.rows[0].timeTick == now + 30000);
    assert(f.rows[1].timeTick == now + 30002);
    assert(sameRow(later, f.rows[2]) && sameRow(independent, f.rows[3]));
    assert(f.core.issueRead(0, now + 30010, bit(0), now + 30010, read));
    assert(f.core.fail(read, 0, now + 30010, bit(0) | bit(1) | bit(2)));
    assert(f.core.finishRead(read, 1, false, now + 30011));
    assert(f.rows[1].timeTick == now + 60010);
    assert(sameRow(later, f.rows[2]));
}

void lifecycle()
{
    Fixture f;
    f.startup(bit(0) | bit(1));
    Ticket ticket;
    assert(f.core.issueInit(0, 121, ticket));
    assert(f.core.finishInit(ticket, InitOutcome::Attempted, 122));
    const auto coldGeneration = f.core.snapshot().generation;
    assert(f.core.park(123));
    assert(f.core.snapshot().phase == WorkerPhase::Parked);
    assert(!f.core.issueInit(1, 124, ticket));
    assert(f.core.acceptInputs(0, true, false, 0, 0, 124) == InputsOutcome::Rejected);
    assert(f.core.cancelPark(125));
    assert(f.core.snapshot().attempted == bit(0));
    assert(f.core.snapshot().generation == coldGeneration);
    assert(f.core.park(126));
    assert(f.core.wake(127));
    assert(f.core.snapshot().phase == WorkerPhase::Boot);
    assert(f.core.snapshot().generation != coldGeneration);
    assert(f.core.snapshot().attempted == 0);
    assert(!f.core.finishInit(ticket, InitOutcome::Succeeded, 128));

    f.startup(bit(0));
    f.complete();
    uint32_t now = 11000;
    assert(f.core.issueRead(0, now, bit(0), now, ticket));
    assert(f.core.apply(ticket, 0, 2, 1, linear, ReadingMode::Accumulate, 5, now));
    assert(f.core.finishRead(ticket, 2, true, now + 1));
    const auto saved = ticket;

    auto generation = f.core.snapshot().generation;
    assert(f.core.acceptInputs(bit(0), false, false, 0, 0, now + 2) != InputsOutcome::Rejected);
    assert(f.core.snapshot().generation == generation);
    assert(f.core.acceptInputs(bit(0), true, false, 0, 0, now + 3) != InputsOutcome::Rejected);
    assert(f.rows[0].timeTick == now + 2001);
    assert(f.core.snapshot().generation != generation);
    generation = f.core.snapshot().generation;

    assert(f.core.park(now + 4));
    assert(f.core.wake(now + 5));
    assert(f.core.snapshot().phase == WorkerPhase::AwaitInputs);
    assert(f.core.snapshot().mode == InitMode::Warm);
    assert(f.core.snapshot().generation != generation);
    assert(f.core.acceptInputs(bit(0), false, false, 0, 0, now + 6) == InputsOutcome::BeginInit);
    f.resetAndBegin(now + 7);
    assert(!f.rows[0].visable && f.rows[0].timeSample == now);
    assert(f.rows[0].sample == 5 && f.rows[0].average == 5);
    assert(f.rows[0].timeTick == now + 2001);
    f.complete(now + 8);
    assert(f.core.due(0, now + 2002));
    assert(!f.core.finishRead(saved, 1, true, now + 2002));

    // Two full requests discard only the prior scan, keeping measurements.
    assert(f.core.acceptInputs(bit(0) | bit(1), true, true, 0, 0, now + 30) == InputsOutcome::BeginInit);
    assert(f.core.snapshot().mode == InitMode::Full);
    f.resetAndBegin(now + 31);
    assert(f.core.issueInit(0, now + 50, ticket));
    assert(f.core.finishInit(ticket, InitOutcome::Failed, now + 51));
    assert(f.core.acceptInputs(bit(0) | bit(1), false, true, 0, 0, now + 52) == InputsOutcome::BeginInit);
    assert(f.core.snapshot().attempted == 0);
    f.resetAndBegin(now + 53);
    assert(!f.core.completeInit(now + 63));
    f.complete(now + 64);
    assert(f.rows[0].sample == 5 && f.rows[0].average == 5);

    // The owner recreates a worker after a safe park without recreating core.
    assert(f.core.park(now + 70));
    assert(f.core.start(now + 71));
    assert(f.core.snapshot().phase == WorkerPhase::Boot);
    assert(f.core.snapshot().mode == InitMode::Cold);
    assert(!f.core.finishInit(ticket, InitOutcome::Succeeded, now + 72));
    const auto restartGeneration = f.core.snapshot().generation;
    assert(!f.core.due(0, now + 10000));
    assert(f.core.fixedSetupComplete(now + 73));
    assert(f.core.acceptInputs(bit(0) | bit(1), false, false, 0, 0, now + 74) ==
           InputsOutcome::BeginInit);
    assert(f.core.snapshot().generation == restartGeneration);
    f.resetAndBegin(now + 75);
    f.complete(now + 86);
}

void identitiesAndTime()
{
    Fixture f;
    f.ready(allRows);
    f.rows[1].sample = 8;
    f.rows[1].average = 6;
    f.rows[1].visable = true;
    f.rows[1].sum = 7;
    f.rows[1].counter = 2;
    f.rows[0] = f.rows[1];
    f.rows[2] = f.rows[1];
    const auto row2 = f.rows[2];
    const auto generation = f.core.snapshot().generation;
    assert(f.core.acceptInputs(1u << SENSOR_NUMBER, true, false, 0, 0, 1000) == InputsOutcome::Rejected);
    assert(f.core.acceptInputs(allRows, true, false, 1u << SENSOR_NUMBER, 0, 1000) == InputsOutcome::Rejected);
    assert(f.core.acceptInputs(allRows, true, false, bit(1), bit(2), 1000) == InputsOutcome::Rejected);
    assert(f.core.snapshot().generation == generation);
    assert(f.core.acceptInputs(allRows, true, false, bit(0) | bit(1), bit(1), 1000) != InputsOutcome::Rejected);
    assert(f.rows[0].sample == 0 && f.rows[0].average == 0);
    assert(f.rows[1].sample == 8 && f.rows[1].average == 6);
    assert(!f.rows[1].visable && f.rows[1].sum == 0 && f.rows[1].counter == 0);
    assert(f.rows[0].timeTick == 11000 && f.rows[1].timeTick == 11000);
    assert(sameRow(row2, f.rows[2]));

    constexpr auto max = std::numeric_limits<uint32_t>::max();
    f.rows[0].timeTick = max - 2;
    assert(!f.core.due(0, max - 2));
    assert(f.core.due(0, max - 1));
    Ticket ticket;
    assert(f.core.issueRead(0, max - 1, bit(0), max - 1, ticket));
    f.rows[0].timeAvg = max - 999;
    assert(f.core.apply(ticket, 0, 1, 1, linear, ReadingMode::Replace, 2, 0));
    assert(f.rows[0].sum == 2 && f.rows[0].counter == 1);
    assert(f.core.finishRead(ticket, 1, true, max));
    assert(f.rows[0].timeTick == 999);
    assert(!f.core.due(0, 999));
    assert(f.core.due(0, 1000));
}

void staleABAAndWarmReset()
{
    Fixture f;
    f.ready(bit(0));
    const uint32_t now = 12000;
    Ticket old, current;
    assert(f.core.issueRead(0, now, bit(0), now, old));
    assert(f.core.cancel(old, now));
    assert(f.core.acceptInputs(bit(1), true, false, 0, 0, now + 1) == InputsOutcome::Accepted);
    assert(f.core.acceptInputs(bit(0), true, false, 0, 0, now + 2) == InputsOutcome::Accepted);
    assert(f.core.issueRead(0, now, bit(0), now + 3, current));
    assert(old.generation != current.generation && old.sequence != current.sequence);
    const auto pendingRead = f.core.snapshot();
    assert(!f.core.apply(old, 0, 1, 2, linear, ReadingMode::Replace, 9, now));
    assert(!f.core.cancel(old, now));
    assert(!f.core.finishRead(old, 1, true, now));
    assert(sameSnapshot(pendingRead, f.core.snapshot()));
    assert(f.core.finishRead(current, 0, true, now + 4));

    assert(f.core.park(now + 5));
    assert(f.core.wake(now + 6));
    assert(f.core.initMode() == InitMode::Warm);
    assert(f.core.acceptInputs(0, true, true, 0, 0, now + 7) == InputsOutcome::BeginInit);
    assert(f.core.initMode() == InitMode::Full);
    f.resetAndBegin(now + 7);
    assert(f.core.completeInit(now + 20));
    assert(f.core.phase() == WorkerPhase::Ready);

    assert(f.core.acceptInputs(bit(0), true, false, 0, 0, now + 21) == InputsOutcome::Accepted);
    assert(f.core.issueRead(0, now + 20000, 0, now + 20000, current));
    const auto beforeRestart = current;
    assert(f.core.cancel(current, now + 20001));
    assert(f.core.park(now + 20002));
    f.startup(bit(0), now + 20003);
    f.complete(now + 20110);
    assert(f.core.issueRead(0, now + 31000, 0, now + 31000, current));
    assert(current.sequence != beforeRestart.sequence);
    assert(current.generation != beforeRestart.generation);
    assert(!f.core.finishRead(beforeRestart, 1, true, now + 31000));
    assert(f.core.finishRead(current, 0, false, now + 31001));
}

void independentInstances()
{
    Fixture a, b;
    a.ready(bit(0));
    b.ready(bit(1));
    Ticket first, second;
    assert(a.core.issueRead(0, 12000, bit(0), 12000, first));
    assert(b.core.issueRead(1, 12000, bit(1), 12000, second));
    assert(!a.core.finishRead(second, 1, true, 12000));
    assert(!b.core.finishRead(first, 1, true, 12000));
    assert(a.core.apply(first, 0, 1, 2, linear, ReadingMode::Replace, 3, 12000));
    assert(b.rows[0].sample == 0);
    assert(b.core.apply(second, 1, 1, 2, linear, ReadingMode::Replace, 4, 12000));
    assert(a.rows[1].sample == 0);
    assert(a.core.finishRead(first, 1, true, 12001));
    assert(b.core.finishRead(second, 1, true, 12002));
}

} // namespace

int main()
{
    initialization();
    reading();
    failedRows();
    invalidatedRows();
    coupledRetries();
    lifecycle();
    identitiesAndTime();
    staleABAAndWarmReset();
    independentInstances();
    std::printf("sensor_core PASS: core=%zu ticket=%zu snapshot=%zu\n",
                sizeof(SensorCore), sizeof(Ticket), sizeof(WorkerSnapshot));
}
