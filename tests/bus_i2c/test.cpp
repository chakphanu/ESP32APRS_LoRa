#include "i2c_lifecycle.h"
#include <cassert>
#include <cstdio>

using namespace fw::bus;
using fw::fsm::Outcome;

namespace {

constexpr I2cProfile pmu{8, 9, 100000};
constexpr I2cProfile sensor{8, 9, 400000};
constexpr I2cProfile other{33, 34, 100000};
constexpr auto stopped = I2cHardwareState::Stopped;
constexpr auto running = I2cHardwareState::Running;
constexpr auto unknown = I2cHardwareState::Unknown;

void expectInactive(const I2cLifecycle &bus, I2cState state)
{
    const auto snap = bus.snapshot();
    assert(snap.lifecycle.state == state);
    assert(snap.active.sda == -1 && snap.active.scl == -1 && snap.active.clockHz == 0);
}

void expectActive(const I2cLifecycle &bus, I2cProfile profile)
{
    const auto snap = bus.snapshot();
    assert(snap.lifecycle.state == I2cState::Ready);
    assert(snap.active.sda == profile.sda && snap.active.scl == profile.scl);
    assert(snap.active.clockHz == profile.clockHz);
}

void start(I2cLifecycle &bus, I2cProfile request, uint32_t clockHz, uint32_t now)
{
    const auto generation = bus.generation();
    assert(bus.requestStart(request, stopped, now) == Outcome::Changed);
    expectInactive(bus, I2cState::Starting);
    assert(bus.generation() == generation);
    assert(bus.finishStart(true, running, clockHz, now + 1) == Outcome::Changed);
    expectActive(bus, {request.sda, request.scl, clockHz});
    assert(bus.generation() == generation + 1);
}

void testFailureRetry()
{
    I2cLifecycle bus(10);
    expectInactive(bus, I2cState::Closed);
    assert(bus.generation() == 0);
    assert(bus.snapshot().lifecycle.sinceMs == 10);
    assert(bus.eligibility(true, pmu) == I2cEligibility::NeedsStart);
    assert(bus.requestStart(pmu, stopped, 11) == Outcome::Changed);
    expectInactive(bus, I2cState::Starting);
    assert(bus.eligibility(true, pmu) == I2cEligibility::Starting);
    assert(bus.finishStart(false, stopped, 100000, 12) == Outcome::Changed);
    expectInactive(bus, I2cState::Failed);
    assert(bus.generation() == 0);
    assert(bus.snapshot().lifecycle.sinceMs == 12);
    assert(bus.eligibility(true, pmu) == I2cEligibility::NeedsStart);
    start(bus, pmu, 100000, 13);
}

void testDuplicateStart()
{
    I2cLifecycle bus;
    start(bus, pmu, 100000, 20);
    assert(bus.requestStart(pmu, running, 23) == Outcome::Unchanged);
    assert(bus.snapshot().lifecycle.sinceMs == 21);
    expectActive(bus, pmu);
    assert(bus.requestStart(other, running, 24) == Outcome::Rejected);
    expectActive(bus, pmu);
    assert(bus.eligibility(true, other) == I2cEligibility::PinConflict);
    assert(bus.generation() == 1);
}

void testEarlyPmuConsumerChange()
{
    I2cLifecycle bus;
    start(bus, pmu, 100000, 30);
    const auto before = bus.snapshot().lifecycle;
    assert(bus.eligibility(true, sensor) == I2cEligibility::Ready);
    assert(bus.eligibility(false, sensor) == I2cEligibility::Disabled);
    assert(bus.eligibility(true, other) == I2cEligibility::PinConflict);
    assert(bus.eligibility(true, pmu) == I2cEligibility::Ready);
    const auto after = bus.snapshot().lifecycle;
    assert(before.state == after.state && before.reason == after.reason);
    assert(before.sinceMs == after.sinceMs && before.lastOutcome == after.lastOutcome);
    assert(before.lastEvent == after.lastEvent && before.retryCount == after.retryCount);
    assert(bus.requestStart(sensor, running, 40) == Outcome::Unchanged);
    expectActive(bus, pmu);
    assert(bus.generation() == 1);
}

void testUnverifiedHardware()
{
    I2cLifecycle bus;
    assert(bus.requestStart(pmu, running, 41) == Outcome::Changed);
    expectInactive(bus, I2cState::Unverified);
    assert(bus.eligibility(true, pmu) == I2cEligibility::Unverified);
    assert(bus.finishStart(true, running, 100000, 42) == Outcome::Rejected);
    assert(bus.requestStart(pmu, running, 43) == Outcome::Rejected);
    assert(bus.requestStart(pmu, unknown, 44) == Outcome::Rejected);
    expectInactive(bus, I2cState::Unverified);
    assert(bus.generation() == 0);
    start(bus, pmu, 100000, 45);

    I2cLifecycle otherBus;
    assert(otherBus.requestStart(pmu, unknown, 50) == Outcome::Changed);
    expectInactive(otherBus, I2cState::Unverified);
    assert(otherBus.generation() == 0);
    start(otherBus, other, 80000, 51);
}

void testOutcomeVerification()
{
    I2cLifecycle bus;
    assert(bus.requestStart(pmu, stopped, 100) == Outcome::Changed);
    assert(bus.finishStart(false, running, 100000, 101) == Outcome::Changed);
    expectInactive(bus, I2cState::Unverified);
    assert(bus.generation() == 0);
    assert(bus.requestStart(pmu, stopped, 102) == Outcome::Changed);
    assert(bus.finishStart(true, stopped, 100000, 103) == Outcome::Changed);
    expectInactive(bus, I2cState::Failed);
    assert(bus.generation() == 0);
    assert(bus.requestStart(pmu, stopped, 104) == Outcome::Changed);
    assert(bus.finishStart(true, unknown, 100000, 105) == Outcome::Changed);
    expectInactive(bus, I2cState::Unverified);
    assert(bus.generation() == 0);
    start(bus, pmu, 0, 106); // Unknown clock does not make verified pins unknown.
}

void testInvalidRequests()
{
    I2cLifecycle bus;
    assert(bus.finishStart(true, running, 100000, 1) == Outcome::Rejected);
    expectInactive(bus, I2cState::Closed);
    const I2cProfile invalid[] = {{-1, 9, 100000}, {8, -1, 100000}, {8, 8, 100000}};
    for (const auto profile : invalid) {
        assert(bus.eligibility(true, profile) == I2cEligibility::InvalidPins);
        assert(bus.requestStart(profile, stopped, 2) == Outcome::Rejected);
        expectInactive(bus, I2cState::Closed);
    }
    assert(bus.requestStart(pmu, stopped, 3) == Outcome::Changed);
    assert(bus.requestStart(pmu, stopped, 4) == Outcome::Deferred);
    assert(bus.requestStart(other, running, 5) == Outcome::Deferred);
    expectInactive(bus, I2cState::Starting);
    assert(bus.snapshot().lifecycle.sinceMs == 3);
    assert(bus.finishStart(true, running, 100000, 6) == Outcome::Changed);
    assert(bus.finishStart(false, stopped, 0, 7) == Outcome::Rejected);
    expectActive(bus, pmu);
    assert(bus.generation() == 1);
    assert(bus.finishStart(true, running, 100000, 8) == Outcome::Rejected);
    assert(bus.generation() == 1);
}

void testObservedBusLoss()
{
    I2cLifecycle bus;
    start(bus, pmu, 100000, 120);
    assert(bus.requestStart(pmu, stopped, 122) == Outcome::Changed);
    expectInactive(bus, I2cState::Failed);
    assert(bus.generation() == 1);
    assert(bus.eligibility(true, pmu) == I2cEligibility::NeedsStart);
    assert(bus.requestStart(pmu, stopped, 123) == Outcome::Changed);
    assert(bus.finishStart(false, stopped, 0, 124) == Outcome::Changed);
    assert(bus.generation() == 1);
    start(bus, pmu, 100000, 125);
    assert(bus.requestStart(pmu, unknown, 127) == Outcome::Changed);
    expectInactive(bus, I2cState::Unverified);
    assert(bus.generation() == 2);
    start(bus, pmu, 100000, 128);
    assert(bus.generation() == 3);
}

void testIndependentBuses()
{
    I2cLifecycle primary;
    I2cLifecycle secondary;
    start(primary, pmu, 100000, 200);
    assert(secondary.requestStart(other, stopped, 201) == Outcome::Changed);
    expectInactive(secondary, I2cState::Starting);
    assert(primary.generation() == 1 && secondary.generation() == 0);
    assert(primary.eligibility(true, sensor) == I2cEligibility::Ready);
    assert(secondary.finishStart(false, stopped, 0, 202) == Outcome::Changed);
    expectInactive(secondary, I2cState::Failed);
    expectActive(primary, pmu);
    start(secondary, other, 400000, 203);
    expectActive(primary, pmu);
    assert(primary.generation() == 1 && secondary.generation() == 1);
    assert(secondary.requestStart(other, stopped, 205) == Outcome::Changed);
    start(secondary, other, 400000, 206);
    assert(primary.generation() == 1 && secondary.generation() == 2);
}

} // namespace

int main()
{
    testFailureRetry();
    testDuplicateStart();
    testEarlyPmuConsumerChange();
    testUnverifiedHardware();
    testOutcomeVerification();
    testInvalidRequests();
    testObservedBusLoss();
    testIndependentBuses();
    std::puts("I2C lifecycle tests passed");
}
