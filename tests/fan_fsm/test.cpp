#include "fan_fsm.h"
#include <cassert>
#include <cstdio>

using namespace fw::sensor;

namespace {

void check(const FanCore &fan, FanPhase phase, float temperature, uint8_t duty,
           FanOutputState validity)
{
    const auto state = fan.snapshot();
    assert(fan.phase() == phase && state.temperature == temperature &&
           state.duty == duty && state.ready == (validity == FanOutputState::Verified));
    assert(fan.output().state == validity && fan.output().known() == (validity != FanOutputState::Unknown));
}

void prepare(FanCore &fan, float temperature, FanAction action, uint8_t duty, uint32_t now)
{
    const auto command = planFanOutput(temperature, fan.output());
    assert(command.action == action && command.duty == duty);
    assert(fan.beginOutput(command, now));
}

void expectClosed(FanCore &fan, uint32_t now)
{
    const auto before = fan.snapshot();
    const auto phase = fan.phase();
    const auto validity = fan.output().state;
    assert(!fan.finishKick(true, now) && !fan.finishKick(false, now));
    assert(!fan.finishSample(true, true, now) && !fan.finishSample(false, false, now));
    assert(!fan.invalidSample(now) && !fan.unavailableSample(60, now));
    assert(!fan.beginOutput(planFanOutput(60, fan.output()), now));
    check(fan, phase, before.temperature, before.duty, validity);
    assert(fan.snapshot().ready == before.ready);
}

void initAndPolicy()
{
    using Out = FanOutputState;
    FanCore fan;
    check(fan, FanPhase::Idle, 0, 0, Out::Unknown);
    assert(!fan.finishInit(true, 0) && !fan.finishStop(true, 0));
    expectClosed(fan, 0);
    assert(fan.beginInit(0));
    check(fan, FanPhase::Initializing, 0, 0, Out::Unknown);
    assert(!fan.beginSample(0) && !fan.beginStop(0) && !fan.beginInit(0));
    assert(!fan.finishStop(true, 0));
    expectClosed(fan, 0);
    assert(fan.finishInit(true, 0));
    check(fan, FanPhase::Idle, 0, 0, Out::Applied);
    assert(!fan.finishInit(true, 0));
    assert(fan.beginSample(0));
    assert(!fan.beginSample(1000) && !fan.beginStop(0) && !fan.beginInit(0));
    assert(!fan.finishSample(true, true, 0) && !fan.finishKick(true, 0));
    prepare(fan, 25, FanAction::Keep, 0, 0);
    assert(!fan.beginSample(1000) && !fan.beginStop(0) && !fan.beginInit(0));
    assert(!fan.beginOutput(planFanOutput(60, fan.output()), 0) && !fan.invalidSample(0));
    assert(fan.finishSample(true, true, 0));
    check(fan, FanPhase::Idle, 25, 0, Out::Verified);
    expectClosed(fan, 1);
    assert(!fan.beginSample(999));

    assert(fan.beginSample(1000));
    check(fan, FanPhase::Sampling, 25, 0, Out::Verified); // Latest record during ADC.
    auto planned = planFanOutput(42.5F, fan.output());
    assert(planned.action == FanAction::Kick && planned.duty == 34);
    assert(fan.beginOutput(planned, 1000));
    check(fan, FanPhase::KickPending, 25, 0, Out::Verified);
    assert(!fan.finishSample(true, true, 1000) && !fan.invalidSample(1000));
    assert(!fan.beginStop(1000) && !fan.beginInit(1000));
    planned = planFanOutput(60, fan.output()); // Completion still belongs to the issued target.
    assert(fan.finishKick(true, 1000));
    check(fan, FanPhase::Kicking, 42.5F, 100, Out::Applied);
    assert(!fan.beginSample(2000) && !fan.beginStop(1500) && !fan.beginInit(1500));
    assert(!fan.finishKick(true, 1500) && !fan.finishStop(true, 1500));
    assert(!fan.beginOutput(planned, 1500));
    assert(fan.finishSample(true, true, 1500)); // The adapter has waited 500 ms.
    check(fan, FanPhase::Idle, 42.5F, 34, Out::Verified);
    expectClosed(fan, 1501);
    assert(!fan.beginSample(1999));

    assert(fan.beginSample(2000));
    prepare(fan, 44.5F, FanAction::Write, 41, 2000);
    assert(fan.finishSample(true, true, 2000));
    assert(fan.beginSample(3000));
    assert(fan.invalidSample(3000));
    check(fan, FanPhase::Idle, 44.5F, 41, Out::Applied);
    expectClosed(fan, 3001);
    assert(fan.beginSample(4000));
    prepare(fan, 44.5F, FanAction::Keep, 41, 4000);
    assert(fan.finishSample(true, true, 4000));
    check(fan, FanPhase::Idle, 44.5F, 41, Out::Verified);

    assert(fan.beginSample(5000));
    prepare(fan, 38.5F, FanAction::Write, 0, 5000);
    assert(fan.finishSample(true, true, 5000));
    check(fan, FanPhase::Idle, 38.5F, 0, Out::Verified);
    assert(fan.beginSample(6000));
    prepare(fan, 40.0F, FanAction::Write, 0, 6000); // A 25% request writes zero again.
    assert(fan.finishSample(true, true, 6000));
    assert(fan.beginSample(7000));
    prepare(fan, 49.0F, FanAction::Write, 58, 7000); // No kick at 50% or above.
    assert(fan.finishSample(true, true, 7000));
    assert(fan.beginSample(8000));
    prepare(fan, 60.0F, FanAction::Write, 100, 8000);
    assert(fan.finishSample(true, true, 8000));
    check(fan, FanPhase::Idle, 60.0F, 100, Out::Verified);
}

void faultsAndOwnership()
{
    using Out = FanOutputState;
    FanCore fan;
    assert(fan.beginInit(0) && fan.finishInit(false, 0));
    check(fan, FanPhase::Idle, 0, 0, Out::Unknown);
    assert(fan.beginSample(0) && fan.invalidSample(0));
    expectClosed(fan, 1);
    assert(!fan.beginSample(999));
    assert(fan.beginSample(1000));
    prepare(fan, 42.5F, FanAction::Kick, 34, 1000);
    assert(fan.finishKick(false, 1000));
    check(fan, FanPhase::Idle, 42.5F, 0, Out::Unknown);
    expectClosed(fan, 1001);

    assert(fan.beginSample(2000));
    prepare(fan, 42.5F, FanAction::Kick, 34, 2000);
    assert(fan.finishKick(true, 2000));
    assert(fan.finishSample(false, false, 2500));
    check(fan, FanPhase::Idle, 42.5F, 100, Out::Unknown);
    expectClosed(fan, 2501);
    assert(!fan.beginSample(2999));
    assert(fan.beginSample(3000));
    prepare(fan, 42.5F, FanAction::Kick, 34, 3000);
    assert(fan.finishKick(true, 3000));
    assert(fan.finishSample(true, false, 3500));
    check(fan, FanPhase::Idle, 42.5F, 34, Out::Unknown);

    assert(fan.beginSample(4000));
    prepare(fan, 60, FanAction::Write, 100, 4000);
    assert(fan.finishSample(true, true, 4000));
    assert(fan.bindingLost(4001) && fan.bindingLost(4002));
    check(fan, FanPhase::Idle, 60, 100, Out::Unknown);
    expectClosed(fan, 4003);
    assert(!fan.beginSample(4999));
    assert(fan.beginSample(5000));
    // A valid temperature after loss does not claim a successful output.
    assert(fan.unavailableSample(25, 5000));
    check(fan, FanPhase::Idle, 25, 100, Out::Unknown);
    expectClosed(fan, 5001);
    assert(fan.beginSample(6000));
    assert(!fan.beginOutput({25, 25, FanAction::Write}, 6000));
    assert(!fan.beginOutput({25, 100, FanAction::Keep}, 6000));
    assert(!fan.beginOutput({25, 100, FanAction::Kick}, 6000));
    prepare(fan, 25, FanAction::Write, 0, 6000);
    assert(!fan.finishSample(false, true, 6000));
    assert(fan.finishSample(true, true, 6000));
    check(fan, FanPhase::Idle, 25, 0, Out::Verified);
    expectClosed(fan, 6001);

    assert(fan.beginSample(7000));
    assert(fan.bindingLost(7001));
    check(fan, FanPhase::Sampling, 25, 0, Out::Unknown);
    assert(!fan.finishSample(true, true, 7001));
    prepare(fan, 42.5F, FanAction::Kick, 34, 7001);
    assert(!fan.unavailableSample(25, 7001));
    assert(fan.finishKick(false, 7001));
    expectClosed(fan, 7002);
}

void handoff()
{
    using Out = FanOutputState;
    FanCore fan;
    assert(fan.beginInit(1) && fan.finishInit(true, 1));
    assert(fan.beginSample(2));
    prepare(fan, 60, FanAction::Write, 100, 2);
    assert(fan.finishSample(true, true, 2));
    assert(fan.beginStop(3));
    check(fan, FanPhase::Stopping, 60, 100, Out::Unknown);
    assert(!fan.beginSample(3) && !fan.finishInit(true, 3));
    expectClosed(fan, 3);
    assert(fan.finishStop(true, 3));
    check(fan, FanPhase::Parked, 60, 0, Out::Applied);
    assert(!fan.finishStop(true, 3));
    expectClosed(fan, 3);
    assert(!fan.beginSample(1001));
    // The next due fanTask is called only after the worker regains control.
    assert(fan.beginSample(1002));
    check(fan, FanPhase::Sampling, 60, 0, Out::Applied);
    prepare(fan, 25, FanAction::Keep, 0, 1002);
    assert(fan.finishSample(true, true, 1002));
    assert(fan.beginStop(1003) && fan.finishStop(false, 1003));
    check(fan, FanPhase::Parked, 25, 0, Out::Unknown);
    assert(!fan.beginSample(2001));
    assert(fan.beginSample(2002));
    prepare(fan, 25, FanAction::Write, 0, 2002);
    assert(fan.finishSample(true, true, 2002));
    assert(fan.beginStop(2003) && fan.finishStop(true, 2003));
    assert(fan.bindingLost(2004));
    check(fan, FanPhase::Parked, 25, 0, Out::Unknown);
    // Recreation resets sample timing and requires zero confirmation.
    assert(fan.beginInit(2005) && fan.finishInit(true, 2005));
    assert(fan.beginSample(2005));
    prepare(fan, 25, FanAction::Keep, 0, 2005);
    assert(fan.finishSample(true, true, 2005));
    check(fan, FanPhase::Idle, 25, 0, Out::Verified);
}

void clockAndInstances()
{
    using Out = FanOutputState;
    FanCore a, b;
    assert(a.beginInit(UINT32_MAX - 500) && a.finishInit(true, UINT32_MAX - 500));
    assert(a.beginSample(UINT32_MAX - 500));
    prepare(a, 25, FanAction::Keep, 0, UINT32_MAX - 500);
    assert(a.finishSample(true, true, UINT32_MAX - 500));
    assert(!a.beginSample(UINT32_MAX) && !a.beginSample(0) && !a.beginSample(498));
    assert(b.beginSample(1)); // The first sample also works if init has not yet run.
    prepare(b, 25, FanAction::Write, 0, 1);
    assert(b.finishSample(true, true, 1));
    assert(a.beginSample(499));
    assert(a.invalidSample(499));
    check(a, FanPhase::Idle, 25, 0, Out::Applied);
    check(b, FanPhase::Idle, 25, 0, Out::Verified);
}

} // namespace

int main()
{
    initAndPolicy();
    faultsAndOwnership();
    handoff();
    clockAndInstances();
    std::puts("Fan FSM policy, operation guards, faults, handoff, clock and instances passed");
}
