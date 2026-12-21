#include "bus/i2c.h"
#include "Wire.h"
#include "esp32-hal-i2c.h"
#include "esp32-hal-periman.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include <cassert>
#include <cstring>
#include <initializer_list>
#include <type_traits>

using namespace fw::bus;

static_assert(!std::is_copy_constructible_v<I2cLease>);
static_assert(!std::is_move_constructible_v<I2cLease>);
static_assert(!std::is_copy_constructible_v<I2cPause>);
static_assert(!std::is_move_constructible_v<I2cPause>);

namespace {
enum class BeginResult { Success, Failed, Stopped, WrongBinding, FailedRunning };

struct Pin {
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    int8_t number = -1;
};
struct Bus {
    bool running = false;
    unsigned begins = 0;
    unsigned clockReads = 0;
    unsigned observations = 0;
    bool clockAvailable = true;
    uint32_t clockHz = 0;
    BeginResult result = BeginResult::Success;
};

Pin pins[40];
Bus buses[2];
StaticSemaphore_t *mutexes[TEST_CONTROLLERS]{};
unsigned mutexCreates = 0;
bool failCreate = false;
int failCreateIndex = -1;
unsigned takes = 0;
unsigned gives = 0;
unsigned successfulTakes = 0;
unsigned held = 0;
TickType_t lastWait = 0;
int taskOne;
int taskTwo;
TaskHandle_t task = &taskOne;
uint32_t now = 0;
void (*takeHook)(SemaphoreHandle_t, TickType_t) = nullptr;

void checkClean()
{
    assert(held == 0);
    for (auto mutex : mutexes)
        assert(!mutex || !mutex->holder);
}

void expectApprovedPins(uint64_t expected)
{
    const auto beforeTakes = takes;
    const auto beforeGives = gives;
    const auto beforeObservations = buses[0].observations + buses[1].observations;
    const auto beforeBegins = buses[0].begins + buses[1].begins;
    assert(approvedI2cPins() == expected);
    assert(approvedI2cPins() == expected);
    assert(takes == beforeTakes && gives == beforeGives);
    assert(buses[0].observations + buses[1].observations == beforeObservations);
    assert(buses[0].begins + buses[1].begins == beforeBegins);
}

constexpr uint64_t primaryPins = (uint64_t{1} << 8) | (uint64_t{1} << 9);
[[maybe_unused]] constexpr uint64_t secondaryPins = (uint64_t{1} << 6) | (uint64_t{1} << 7);

void expectLease(int controller, uint32_t waitMs, I2cStatus status)
{
    I2cLease lease(controller, waitMs);
    assert(lease.status() == status);
    assert(static_cast<bool>(lease) == (status == I2cStatus::Ready));
    assert((lease.wire() != nullptr) == (status == I2cStatus::Ready));
    assert((lease.generation() != 0) == (status == I2cStatus::Ready));
    if (status != I2cStatus::Ready)
        assert(lease.startupClockHz() == 0);
}

void expectRequest(int controller, bool enabled, int sda, int scl, I2cStatus status)
{
    I2cLease lease(controller, 500, enabled, sda, scl);
    assert(lease.status() == status);
    assert(static_cast<bool>(lease) == (status == I2cStatus::Ready));
    assert((lease.generation() != 0) == (status == I2cStatus::Ready));
}

void expectGeneration(int controller, uint32_t generation)
{
    I2cLease lease(controller, 0);
    assert(lease);
    const auto before = buses[controller];
    const auto time = now;
    const auto acquireCount = takes;
    const auto releaseCount = gives;
    assert(lease.generation() == generation);
    assert(lease.generation() == generation);
    assert(buses[controller].observations == before.observations);
    assert(buses[controller].clockReads == before.clockReads);
    assert(buses[controller].begins == before.begins);
    assert(now == time && takes == acquireCount && gives == releaseCount);
}

void normal()
{
    expectApprovedPins(0);
    expectLease(0, 0, I2cStatus::MutexUnavailable);
    assert(recoverI2c(0, 0) == I2cStatus::MutexUnavailable);
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::MutexUnavailable);
    failCreate = true;
    assert(!initializeI2cOwners());
    assert(held == 0);
    expectLease(0, 0, I2cStatus::MutexUnavailable);
    failCreate = false;
    assert(initializeI2cOwners());
    assert(initializeI2cOwners());
    assert(mutexCreates == TEST_CONTROLLERS);
    expectLease(0, 0, I2cStatus::NotApproved);
    assert(recoverI2c(0, 0) == I2cStatus::NotApproved);
    const auto takesBeforeDisabled = takes;
    expectRequest(0, false, -1, -1, I2cStatus::Disabled);
    assert(approveI2c(0, false, -1, -1, 0) == I2cStatus::Disabled);
    assert(takes == takesBeforeDisabled && buses[0].observations == 0);
    expectRequest(0, true, 8, 9, I2cStatus::NotApproved);
    expectRequest(0, true, -1, 9, I2cStatus::InvalidPins);
    assert(approveI2c(0, false, -1, -1, 0) == I2cStatus::Disabled);
    for (const int pin : {-1, 9, 24, 35, 40, 256})
        assert(approveI2c(0, true, pin, 9, 100000) == I2cStatus::InvalidPins);
    assert(approveI2c(-1, true, 8, 9, 100000) == I2cStatus::Unsupported);
    expectLease(2, 0, I2cStatus::Unsupported);
    assert(recoverI2c(2, 0) == I2cStatus::Unsupported);
    assert(buses[0].begins == 0);
    expectApprovedPins(0);

    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    expectApprovedPins(primaryPins);
    assert(buses[0].begins == 1 && buses[0].clockHz == 100000);
    expectGeneration(0, 1);
    const auto afterStart = now;
    assert(approveI2c(0, true, 8, 9, 400000) == I2cStatus::Ready);
    assert(recoverI2c(0, 200) == I2cStatus::Ready);
    assert(approveI2c(0, false, -1, -1, 0) == I2cStatus::Disabled);
    assert(approveI2c(0, true, 9, 8, 100000) == I2cStatus::PinConflict);
    expectApprovedPins(primaryPins);
    expectRequest(0, true, 9, 8, I2cStatus::PinConflict);
    expectRequest(0, false, 8, 9, I2cStatus::Disabled);
    buses[0].clockHz = 400000;
    expectRequest(0, true, 8, 9, I2cStatus::Ready);
    assert(buses[0].begins == 1 && buses[0].clockHz == 400000);
    expectGeneration(0, 1);
    {
        I2cLease owner(0, 200);
        assert(owner && owner.wire() == &Wire && held == 1 && lastWait == 20);
        assert(owner.startupClockHz() == 100000);
        assert(owner.generation() == 1);
        expectLease(0, 0, I2cStatus::NestedLease);
        assert(recoverI2c(0, 0) == I2cStatus::NestedLease);
        if (TEST_CONTROLLERS == 2) {
            expectLease(1, 500, I2cStatus::NestedLease);
            assert(recoverI2c(1, 500) == I2cStatus::NestedLease);
        }
        task = &taskTwo;
        expectLease(0, 500, I2cStatus::Busy);
        assert(lastWait == 50 && owner.wire() == nullptr && held == 1);
        assert(owner.generation() == 0);
        assert(recoverI2c(0, 200) == I2cStatus::Busy);
        assert(lastWait == 20 && held == 1);
        expectLease(0, 0, I2cStatus::Busy);
        assert(lastWait == 0);
        task = &taskOne;
        assert(owner.wire() == &Wire);
        assert(owner.generation() == 1);
    }
    checkClean();
    expectLease(0, 0, I2cStatus::Ready);
    assert(buses[0].begins == 1 && buses[0].clockReads == 1 && now == afterStart);
    checkClean();
}

void pauseAdmission()
{
    {
        I2cPause pause;
        assert(!pause && pause.status() == I2cStatus::MutexUnavailable);
        pause.commit();
        assert(!resumeI2c());
    }
    assert(initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    const unsigned observations = buses[0].observations;
    {
        I2cPause pause;
        assert(pause && pause.status() == I2cStatus::Ready);
        checkClean();
        const unsigned before = takes;
        expectLease(0, 500, I2cStatus::Paused);
        expectRequest(0, true, 8, 9, I2cStatus::Paused);
        task = &taskTwo;
        expectLease(0, 500, I2cStatus::Paused);
        assert(takes == before && buses[0].observations == observations);
        task = &taskOne;
    }
    expectLease(0, 0, I2cStatus::Ready);
    assert(buses[0].begins == 1);
    expectGeneration(0, 1);
    checkClean();
}

void pauseBusy()
{
    assert(initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
#if TEST_CONTROLLERS == 2
    assert(approveI2c(1, true, 6, 7, 100000) == I2cStatus::Ready);
#endif
    for (int controller = 0; controller < TEST_CONTROLLERS; ++controller) {
        {
            I2cLease inFlight(controller, 0);
            assert(inFlight);
            const auto acquired = successfulTakes;
            {
                I2cPause nested;
                assert(!nested && nested.status() == I2cStatus::NestedLease);
            }
            assert(successfulTakes == acquired && held == 1);
            task = &taskTwo;
            {
                I2cPause busy;
                assert(!busy && busy.status() == I2cStatus::Busy);
                assert(lastWait == 0 && held == 1);
                assert(!resumeI2c());
                busy.commit();
            }
            if (TEST_CONTROLLERS == 2) {
                // Rollback opens the first controller if the second is busy.
                expectLease(1 - controller, 0, I2cStatus::Ready);
            }
            task = &taskOne;
            assert(inFlight && held == 1);
        }
        checkClean();
        I2cPause retry;
        assert(retry);
        checkClean();
    }
    expectLease(0, 0, I2cStatus::Ready);
}

void pauseCommit()
{
    assert(initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    {
        I2cPause pause;
        assert(pause);
        assert(!resumeI2c());
        {
            I2cPause nested;
            assert(!nested && nested.status() == I2cStatus::NestedLease);
            nested.commit();
        }
        task = &taskTwo;
        // A different task cannot commit or resume the existing gate.
        pause.commit();
        assert(!resumeI2c());
        {
            I2cPause other;
            assert(!other && other.status() == I2cStatus::Paused);
            other.commit();
        }
        task = &taskOne;
        assert(!resumeI2c());
        expectLease(0, 0, I2cStatus::Paused);
    }
    expectLease(0, 0, I2cStatus::Ready);
    {
        I2cPause pause;
        assert(pause);
        pause.commit();
        pause.commit();
    }
    checkClean();
    expectLease(0, 0, I2cStatus::Paused);
    task = &taskTwo;
    assert(!resumeI2c());
    expectLease(0, 0, I2cStatus::Paused);
    task = &taskOne;
    assert(resumeI2c());
    assert(!resumeI2c());
    expectLease(0, 0, I2cStatus::Ready);
    expectGeneration(0, 1);
}

void pauseRace()
{
    assert(initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    const auto observations = buses[0].observations;
    const auto released = gives;
    // Simulate a waiter preempted before taking its mutex. On its next CPU
    // slice the power loop has already closed admission and drained the bus.
    takeHook = [](SemaphoreHandle_t mutex, TickType_t wait) {
        assert(mutex == mutexes[0] && wait == 50);
        task = &taskTwo;
        I2cPause pause;
        assert(pause);
        pause.commit();
        checkClean();
        task = &taskOne;
    };
    expectLease(0, 500, I2cStatus::Paused);
    assert(gives == released + TEST_CONTROLLERS + 1);
    assert(buses[0].observations == observations);
    checkClean();
    task = &taskTwo;
    assert(resumeI2c());
    expectGeneration(0, 1);
    task = &taskOne;
    expectLease(0, 0, I2cStatus::Ready);

#if TEST_CONTROLLERS == 2
    // A new client cannot start on the first bus between the two probes.
    takeHook = [](SemaphoreHandle_t mutex, TickType_t wait) {
        assert(mutex == mutexes[0] && wait == 0 && held == 0);
        takeHook = [](SemaphoreHandle_t second, TickType_t secondWait) {
            assert(second == mutexes[1] && secondWait == 0 && held == 0);
            task = &taskTwo;
            expectLease(0, 500, I2cStatus::Paused);
            task = &taskOne;
        };
    };
    I2cPause pause;
    assert(pause && !takeHook);
    checkClean();
#endif
}

void pauseMissingMutex()
{
#if TEST_CONTROLLERS == 2
    failCreateIndex = 1;
    assert(!initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    {
        I2cPause pause;
        assert(!pause && pause.status() == I2cStatus::MutexUnavailable);
        checkClean();
    }
    expectLease(0, 0, I2cStatus::Ready);
    failCreateIndex = -1;
    assert(initializeI2cOwners());
#else
    assert(initializeI2cOwners());
#endif
    // A controller without an approved mapping can still be safely drained.
    I2cPause pause;
    assert(pause);
    checkClean();
    expectLease(TEST_CONTROLLERS, 0, I2cStatus::Unsupported);
}

void pauseRecovery()
{
    assert(i2cRecoveryStatus(0) == I2cStatus::MutexUnavailable);
    assert(initializeI2cOwners());
    assert(i2cRecoveryStatus(TEST_CONTROLLERS) == I2cStatus::Unsupported);
    assert(i2cRecoveryStatus(0) == I2cStatus::NotApproved);
    buses[0].result = BeginResult::Failed;
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::BeginFailed);
    const auto afterFailure = buses[0].observations;
    assert(i2cRecoveryStatus(0) == I2cStatus::RecoveryRequired);
    assert(buses[0].observations == afterFailure);
    {
        I2cPause pause;
        assert(pause);
        expectLease(0, 0, I2cStatus::Paused);
        assert(i2cRecoveryStatus(0) == I2cStatus::RecoveryRequired);
        task = &taskTwo;
        assert(i2cRecoveryStatus(0) == I2cStatus::Paused);
        assert(recoverI2c(0, 500) == I2cStatus::Paused);
        task = &taskOne;
        assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Paused);
        assert(buses[0].observations == afterFailure);
        buses[0].result = BeginResult::Success;
        assert(recoverI2c(0, 0) == I2cStatus::Ready);
        const auto afterRecovery = buses[0].observations;
        assert(i2cRecoveryStatus(0) == I2cStatus::Ready);
        assert(buses[0].observations == afterRecovery);
        pause.commit();
    }
    assert(resumeI2c());
    // The advisory query reports the recorded status, even after a hardware
    // loss. A normal lease or an explicit recovery discovers the loss.
    buses[0].running = false;
    pins[8] = {};
    pins[9] = {};
    const auto beforeLoss = buses[0].observations;
    assert(i2cRecoveryStatus(0) == I2cStatus::Ready);
    assert(buses[0].observations == beforeLoss);
    expectLease(0, 0, I2cStatus::BusLost);
    assert(i2cRecoveryStatus(0) == I2cStatus::RecoveryRequired);
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    expectGeneration(0, 2);
    {
        I2cLease heldLease(0, 0);
        assert(heldLease);
        assert(i2cRecoveryStatus(0) == I2cStatus::NestedLease);
        task = &taskTwo;
        assert(i2cRecoveryStatus(0) == I2cStatus::Busy && lastWait == 0);
        task = &taskOne;
    }
    pins[8].number = 1;
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    const auto observations = buses[0].observations;
    assert(i2cRecoveryStatus(0) == I2cStatus::HardwareUnverified);
    assert(buses[0].observations == observations);
}

void failedLeaseDoesNotStart()
{
    assert(initializeI2cOwners());
    buses[0].result = BeginResult::Failed;
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::BeginFailed);
    const unsigned attempts = buses[0].begins;
    const unsigned observations = buses[0].observations;
    buses[0].result = BeginResult::Success;
    {
        I2cLease lease(0, 0);
        assert(buses[0].begins == attempts && buses[0].observations == observations);
        assert(lease.status() == I2cStatus::RecoveryRequired && !lease);
    }
    {
        I2cLease lease(0, 500, true, 8, 9);
        assert(buses[0].begins == attempts && buses[0].observations == observations);
        assert(lease.status() == I2cStatus::RecoveryRequired && !lease);
    }
}

void lostLeaseDoesNotStart()
{
    assert(initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    buses[0].running = false;
    pins[8] = {};
    pins[9] = {};
    expectLease(0, 0, I2cStatus::BusLost);
    const unsigned attempts = buses[0].begins;
    const unsigned observations = buses[0].observations;
    {
        I2cLease lease(0, 500, true, 8, 9);
        assert(buses[0].begins == attempts && buses[0].observations == observations);
        assert(lease.status() == I2cStatus::RecoveryRequired && !lease);
    }
    {
        I2cLease lease(0, 0);
        assert(buses[0].begins == attempts && buses[0].observations == observations);
        assert(lease.status() == I2cStatus::RecoveryRequired && !lease);
    }
}

void failure()
{
    assert(initializeI2cOwners());
    pins[8].type = ESP32_BUS_TYPE_UART_TX;
    assert(approveI2c(0, true, 8, 9, 0) == I2cStatus::PinConflict);
    expectApprovedPins(primaryPins);
    assert(buses[0].begins == 0);
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    pins[8] = {ESP32_BUS_TYPE_I2C_MASTER_SDA, 1};
    assert(recoverI2c(0, 200) == I2cStatus::PinConflict);
    pins[8] = {ESP32_BUS_TYPE_GPIO, -1};
    assert(recoverI2c(0, 200) == I2cStatus::PinConflict);
    assert(buses[0].begins == 0);
    pins[8].type = ESP32_BUS_TYPE_INIT;
    buses[0].result = BeginResult::Failed;
    expectRequest(0, true, 7, 8, I2cStatus::PinConflict);
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    assert(buses[0].begins == 0);
    assert(recoverI2c(0, 200) == I2cStatus::BeginFailed);
    expectApprovedPins(primaryPins);
    assert(buses[0].begins == 1);
    checkClean();
    assert(approveI2c(0, true, 5, 6, 400000) == I2cStatus::PinConflict);
    pins[8].type = ESP32_BUS_TYPE_GPIO;
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    assert(recoverI2c(0, 0) == I2cStatus::PinConflict);
    assert(buses[0].begins == 1);
    pins[8].type = ESP32_BUS_TYPE_INIT;
    buses[0].result = BeginResult::Stopped;
    assert(recoverI2c(0, 0) == I2cStatus::BeginFailed);
    assert(buses[0].begins == 2);
    buses[0].result = BeginResult::Success;
    expectRequest(0, true, 8, 9, I2cStatus::RecoveryRequired);
    assert(buses[0].begins == 2);
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    expectRequest(0, true, 8, 9, I2cStatus::Ready);
    assert(buses[0].begins == 3 && buses[0].clockHz == 100000);
    expectGeneration(0, 1);
    checkClean();
}

void external()
{
    assert(initializeI2cOwners());
    buses[0].running = true;
    pins[8] = {ESP32_BUS_TYPE_I2C_MASTER_SDA, 0};
    pins[9] = {ESP32_BUS_TYPE_I2C_MASTER_SCL, 0};
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::HardwareUnverified);
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(recoverI2c(0, 0) == I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 0);
    buses[0].running = false;
    pins[8] = {};
    pins[9] = {};
    buses[0].result = BeginResult::WrongBinding;
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 0);
    assert(recoverI2c(0, 0) == I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 1);
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(recoverI2c(0, 0) == I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 1);
    buses[0].running = false;
    pins[8] = {};
    pins[9] = {};
    buses[0].result = BeginResult::FailedRunning;
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 1);
    assert(recoverI2c(0, 0) == I2cStatus::HardwareUnverified);
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 2);
    checkClean();
    buses[0].running = false;
    pins[8] = {};
    pins[9] = {};
    buses[0].result = BeginResult::Success;
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    expectGeneration(0, 1);
}

void lost()
{
    assert(initializeI2cOwners());
    assert(approveI2c(0, true, 8, 9, 100000) == I2cStatus::Ready);
    pins[8].number = 1;
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    pins[8].number = 0;
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(recoverI2c(0, 0) == I2cStatus::HardwareUnverified);
    buses[0].running = false;
    assert(recoverI2c(0, 0) == I2cStatus::PinConflict);
    pins[8] = {};
    pins[9] = {};
    expectLease(0, 0, I2cStatus::HardwareUnverified);
    assert(buses[0].begins == 1);
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    expectLease(0, 0, I2cStatus::Ready);
    assert(buses[0].begins == 2);
    expectGeneration(0, 2);
    buses[0].running = false;
    pins[8] = {ESP32_BUS_TYPE_GPIO, -1};
    pins[9] = {};
    expectLease(0, 0, I2cStatus::BusLost);
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    assert(recoverI2c(0, 0) == I2cStatus::PinConflict);
    assert(buses[0].begins == 2);
    pins[8] = {};
    buses[0].clockHz = 400000;
    buses[0].result = BeginResult::Failed;
    assert(recoverI2c(0, 0) == I2cStatus::BeginFailed);
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    buses[0].result = BeginResult::Success;
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    {
        I2cLease retry(0, 0);
        assert(retry && retry.startupClockHz() == 100000);
        assert(buses[0].clockHz == 100000);
        assert(retry.generation() == 3);
    }
    assert(buses[0].begins == 4);
    checkClean();
    // Recovery can discover the bus loss itself, but cannot run while a lease
    // is outstanding. The failed attempt must not release that lease.
    {
        I2cLease owner(0, 0);
        assert(owner);
        buses[0].running = false;
        pins[8] = {};
        pins[9] = {};
        assert(recoverI2c(0, 200) == I2cStatus::NestedLease);
        task = &taskTwo;
        assert(recoverI2c(0, 500) == I2cStatus::Busy);
        assert(lastWait == 50 && held == 1 && buses[0].begins == 4);
        task = &taskOne;
    }
    // An unavailable clock readback does not invalidate a verified binding.
    buses[0].clockAvailable = false;
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    {
        I2cLease retry(0, 0);
        assert(retry && retry.startupClockHz() == 0);
        assert(retry.generation() == 4);
    }
    assert(buses[0].begins == 5);
    // Direct recovery must also revoke a lost mapping before rejecting a pin
    // claim, without starting or reclaiming the pin.
    buses[0].running = false;
    pins[8] = {ESP32_BUS_TYPE_GPIO, -1};
    pins[9] = {};
    assert(recoverI2c(0, 200) == I2cStatus::PinConflict);
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    assert(buses[0].begins == 5 && pins[8].type == ESP32_BUS_TYPE_GPIO);
    checkClean();
}

void disjoint()
{
    assert(initializeI2cOwners());
    // Do not take a GPIO belonging to another device during boot.
    pins[9].type = ESP32_BUS_TYPE_GPIO;
    assert(approveI2c(0, true, 8, 9, 2000000) == I2cStatus::PinConflict);
    assert(buses[0].begins == 0);
    pins[9] = {};
    expectLease(0, 0, I2cStatus::RecoveryRequired);
    assert(buses[0].begins == 0);
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    expectLease(0, 0, I2cStatus::Ready);
    assert(buses[0].clockHz == 1000000);
#if TEST_CONTROLLERS == 2
    buses[1].result = BeginResult::Failed;
    assert(approveI2c(1, true, 6, 7, 100000) == I2cStatus::BeginFailed);
    expectApprovedPins(primaryPins | secondaryPins);
    buses[1].result = BeginResult::Success;
    {
        I2cLease first(0, 0);
        assert(first && first.startupClockHz() == 1000000);
        assert(first.generation() == 1);
        task = &taskTwo;
        assert(recoverI2c(1, 0) == I2cStatus::Ready);
        {
            I2cLease second(1, 0);
            assert(second && second.wire() == &Wire1 && held == 2);
            assert(second.startupClockHz() == 100000);
            assert(second.generation() == 1);
            expectLease(0, 500, I2cStatus::NestedLease);
        }
        task = &taskOne;
    }
    assert(buses[0].begins == 1 && buses[1].begins == 2);
    buses[1].running = false;
    pins[6] = {};
    pins[7] = {};
    assert(recoverI2c(1, 0) == I2cStatus::Ready);
    expectGeneration(0, 1);
    expectGeneration(1, 2);
#endif
    checkClean();
}

void overlap()
{
    assert(initializeI2cOwners());
#if TEST_CONTROLLERS == 2
#if defined(CONFIG_IDF_TARGET_ESP32C6)
    assert(approveI2c(1, true, 7, 6, 100000) == I2cStatus::InvalidPins);
#endif
    buses[0].result = BeginResult::Failed;
    assert(approveI2c(0, true, 5, 6, 100000) == I2cStatus::BeginFailed);
    assert(approveI2c(1, true, 6, 7, 100000) == I2cStatus::PinConflict);
    expectApprovedPins((uint64_t{1} << 5) | (uint64_t{1} << 6));
    assert(buses[1].begins == 0);
    assert(recoverI2c(1, 0) == I2cStatus::NotApproved);
    checkClean();
#if !defined(CONFIG_IDF_TARGET_ESP32C6)
    assert(approveI2c(1, true, 8, 9, 100000) == I2cStatus::Ready);
    buses[0].result = BeginResult::Success;
    assert(recoverI2c(0, 0) == I2cStatus::Ready);
    {
        I2cLease first(0, 0);
        assert(first && first.wire() == &Wire);
        task = &taskTwo;
        {
            I2cLease second(1, 0);
            assert(second && second.wire() == &Wire1 && held == 2);
            expectLease(0, 500, I2cStatus::NestedLease);
        }
        task = &taskOne;
    }
    assert(buses[0].begins == 2 && buses[1].begins == 1);
#endif
#else
    expectLease(1, 0, I2cStatus::Unsupported);
    assert(approveI2c(1, true, 6, 7, 100000) == I2cStatus::Unsupported);
#endif
    checkClean();
}
} // namespace

TwoWire Wire(0);
#if TEST_CONTROLLERS == 2
TwoWire Wire1(1);
#endif

bool TwoWire::begin(int sda, int scl, uint32_t clockHz)
{
    Bus &bus = buses[controller_];
    assert(mutexes[controller_]->holder == task);
    assert(sda >= 0 && scl >= 0);
    ++bus.begins;
    // The real Wire returns true before checking pins when already running.
    if (bus.running)
        return true;
    // Model destructive pin takeover in the HAL on begin.
    pins[sda] = {};
    pins[scl] = {};
    if (bus.result == BeginResult::Failed)
        return false;
    if (bus.result == BeginResult::Stopped)
        return true;
    bus.running = true;
    bus.clockHz = clockHz == 0 ? 100000 : clockHz > 1000000 ? 1000000 : clockHz;
    pins[sda] = {ESP32_BUS_TYPE_I2C_MASTER_SDA, static_cast<int8_t>(controller_)};
    pins[scl] = {ESP32_BUS_TYPE_I2C_MASTER_SCL, static_cast<int8_t>(controller_)};
    if (bus.result == BeginResult::WrongBinding)
        pins[sda].type = ESP32_BUS_TYPE_I2C_MASTER_SCL;
    return bus.result != BeginResult::FailedRunning;
}

uint32_t TwoWire::getClock()
{
    assert(mutexes[controller_]->holder == task);
    ++buses[controller_].clockReads;
    return buses[controller_].clockAvailable ? buses[controller_].clockHz : 0;
}
bool i2cIsInit(uint8_t controller)
{
    assert(controller < TEST_CONTROLLERS);
    assert(mutexes[controller]->holder == task);
    ++buses[controller].observations;
    return buses[controller].running;
}
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin)
{
    assert(pin < 40);
    return pins[pin].type;
}
int8_t perimanGetPinBusNum(uint8_t pin)
{
    assert(pin < 40);
    return pins[pin].number;
}

SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *storage)
{
    if (failCreate || static_cast<int>(mutexCreates) == failCreateIndex)
        return nullptr;
    assert(mutexCreates < TEST_CONTROLLERS);
    mutexes[mutexCreates++] = storage;
    return storage;
}
BaseType_t xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait)
{
    assert(mutex);
    ++takes;
    lastWait = wait;
    if (takeHook) {
        auto hook = takeHook;
        takeHook = nullptr;
        hook(mutex, wait);
    }
    if (mutex->holder)
        return pdFALSE;
    mutex->holder = task;
    ++held;
    ++successfulTakes;
    return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t mutex)
{
    assert(mutex && mutex->holder == task && held);
    mutex->holder = nullptr;
    ++gives;
    --held;
    return pdTRUE;
}
TaskHandle_t xSemaphoreGetMutexHolder(SemaphoreHandle_t mutex)
{
    assert(mutex);
    return mutex->holder;
}
TaskHandle_t xTaskGetCurrentTaskHandle() { return task; }
uint32_t millis() { return ++now; }

int main(int argc, char **argv)
{
    assert(argc == 2);
    if (std::strcmp(argv[1], "normal") == 0)
        normal();
    else if (std::strcmp(argv[1], "pause_admission") == 0)
        pauseAdmission();
    else if (std::strcmp(argv[1], "pause_busy") == 0)
        pauseBusy();
    else if (std::strcmp(argv[1], "pause_commit") == 0)
        pauseCommit();
    else if (std::strcmp(argv[1], "pause_race") == 0)
        pauseRace();
    else if (std::strcmp(argv[1], "pause_missing_mutex") == 0)
        pauseMissingMutex();
    else if (std::strcmp(argv[1], "pause_recovery") == 0)
        pauseRecovery();
    else if (std::strcmp(argv[1], "failure") == 0)
        failure();
    else if (std::strcmp(argv[1], "no_retry_failed") == 0)
        failedLeaseDoesNotStart();
    else if (std::strcmp(argv[1], "no_retry_lost") == 0)
        lostLeaseDoesNotStart();
    else if (std::strcmp(argv[1], "external") == 0)
        external();
    else if (std::strcmp(argv[1], "lost") == 0)
        lost();
    else if (std::strcmp(argv[1], "disjoint") == 0)
        disjoint();
    else {
        assert(std::strcmp(argv[1], "overlap") == 0);
        overlap();
    }
    checkClean();
    assert(takes >= successfulTakes && successfulTakes == gives);
}
