#include "bus/i2c.h"
#include "i2c_lifecycle.h"

#include <Arduino.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp32-hal-i2c.h>
#include <esp32-hal-periman.h>
#include <esp_idf_version.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <atomic>
#include <cstdlib>

namespace fw::bus {

struct I2cOwner {
    TwoWire *wire;
    uint8_t controller;
    StaticSemaphore_t storage{};
    SemaphoreHandle_t mutex = nullptr;
    I2cProfile approved{};
    I2cLifecycle lifecycle{};
};

namespace {

// Match the availability guard in Wire.h in both Arduino core versions.
I2cOwner owners[] = {
    {&Wire, 0},
#if ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5, 4, 0)
#if SOC_I2C_NUM > 1
    {&Wire1, 1},
#endif
#elif SOC_HP_I2C_NUM > 1
    {&Wire1, 1},
#endif
};

constexpr int controllerCount = sizeof(owners) / sizeof(owners[0]);

std::atomic<TaskHandle_t> pauseOwner{nullptr};
// Accessed only by the task currently owning the admission gate.
bool pauseCommitted = false;

bool admissionAllowed(TaskHandle_t task, bool power)
{
    const auto pausedBy = pauseOwner.load();
    return !pausedBy || (power && task == pausedBy);
}

bool supported(int controller)
{
    return controller >= 0 && controller < controllerCount;
}

bool validPin(int pin)
{
    return pin >= 0 && pin < SOC_GPIO_PIN_COUNT && GPIO_IS_VALID_OUTPUT_GPIO(pin);
}

bool validPins(int controller, int sda, int scl)
{
#if defined(CONFIG_IDF_TARGET_ESP32C6)
    // The C6 LP controller uses fixed IO mux pads (SDK hal/i2c_ll.h).
    if (controller == 1 && (sda != 6 || scl != 7))
        return false;
#else
    (void)controller;
#endif
    return sda != scl && validPin(sda) && validPin(scl);
}

bool samePins(I2cProfile profile, int sda, int scl)
{
    return profile.sda == sda && profile.scl == scl;
}

bool overlaps(I2cProfile profile, int sda, int scl)
{
    return profile.sda == sda || profile.sda == scl ||
           profile.scl == sda || profile.scl == scl;
}

bool hasApproval(const I2cOwner &owner)
{
    return owner.approved.sda >= 0;
}

uint64_t pinMask(int pin)
{
    return pin >= 0 && pin < 64 ? uint64_t{1} << pin : 0;
}

bool pinAvailable(int pin)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_INIT;
}

I2cHardwareState observe(const I2cOwner &owner, I2cProfile profile)
{
    if (!i2cIsInit(owner.controller))
        return I2cHardwareState::Stopped;
    if (perimanGetPinBusType(profile.sda) == ESP32_BUS_TYPE_I2C_MASTER_SDA &&
        perimanGetPinBusNum(profile.sda) == owner.controller &&
        perimanGetPinBusType(profile.scl) == ESP32_BUS_TYPE_I2C_MASTER_SCL &&
        perimanGetPinBusNum(profile.scl) == owner.controller)
        return I2cHardwareState::Running;
    return I2cHardwareState::Unknown;
}

// Called only for an already Ready lifecycle, under the controller mutex.
I2cStatus verifyReady(I2cOwner &owner, I2cHardwareState observed)
{
    auto &lifecycle = owner.lifecycle;
    if (observed == I2cHardwareState::Running)
        return lifecycle.eligibility(true, owner.approved) == I2cEligibility::Ready
                   ? I2cStatus::Ready : I2cStatus::PinConflict;

    lifecycle.requestStart(owner.approved, observed, millis());
    return observed == I2cHardwareState::Stopped ? I2cStatus::BusLost
                                                 : I2cStatus::HardwareUnverified;
}

// Only the serialized board owner may start or recover a controller under
// its mutex. Neither startup nor recovery may reclaim existing pin claims.
I2cStatus startApproved(I2cOwner &owner)
{
    auto &lifecycle = owner.lifecycle;
    const I2cProfile profile = owner.approved;
    const auto observed = observe(owner, profile);

    if (lifecycle.state() == I2cState::Ready) {
        const auto status = verifyReady(owner, observed);
        if (status != I2cStatus::BusLost)
            return status;
        // The explicit recovery request may attempt one start after revoking
        // the lost Ready mapping. The stopped observation still applies.
    }

    // A running controller without a verified start by this owner is
    // unverified even if its pins happen to match.
    if (observed != I2cHardwareState::Stopped) {
        lifecycle.requestStart(profile, I2cHardwareState::Unknown, millis());
        return I2cStatus::HardwareUnverified;
    }
    if (!pinAvailable(profile.sda) || !pinAvailable(profile.scl))
        return I2cStatus::PinConflict;

    if (lifecycle.requestStart(profile, observed, millis()) != fsm::Outcome::Changed ||
        lifecycle.state() != I2cState::Starting)
        return I2cStatus::HardwareUnverified;

    const bool began = owner.wire->begin(profile.sda, profile.scl, profile.clockHz);
    const auto after = observe(owner, profile);
    const uint32_t clock = began && after == I2cHardwareState::Running ? owner.wire->getClock() : 0;
    lifecycle.finishStart(began, after, clock, millis());
    if (lifecycle.state() == I2cState::Ready)
        return I2cStatus::Ready;
    return lifecycle.state() == I2cState::Failed ? I2cStatus::BeginFailed
                                                 : I2cStatus::HardwareUnverified;
}

} // namespace

bool initializeI2cOwners()
{
    bool ok = true;
    for (auto &owner : owners) {
        if (!owner.mutex)
            owner.mutex = xSemaphoreCreateMutexStatic(&owner.storage);
        if (!owner.mutex)
            ok = false;
    }
    return ok;
}

I2cPause::I2cPause()
{
    const auto task = xTaskGetCurrentTaskHandle();
    if (!task)
        return;

    TaskHandle_t expected = nullptr;
    if (!pauseOwner.compare_exchange_strong(expected, task)) {
        status_ = expected == task ? I2cStatus::NestedLease : I2cStatus::Paused;
        return;
    }
    pauseCommitted = false;

    // Close admission before testing any mutex. Each lease takes and returns
    // one real mutex, then later acquirers must recheck the closed gate.
    for (int controller = 0; controller < controllerCount; ++controller) {
        I2cLease lock;
        status_ = lock.take(controller, 0, I2cLease::Access::Power);
        if (status_ != I2cStatus::Ready) {
            pauseOwner.store(nullptr);
            return;
        }
    }
    rollback_ = true;
}

I2cPause::~I2cPause()
{
    if (!rollback_)
        return;
    if (pauseOwner.load() != xTaskGetCurrentTaskHandle())
        std::abort();
    pauseOwner.store(nullptr);
}

void I2cPause::commit()
{
    if (rollback_ && pauseOwner.load() == xTaskGetCurrentTaskHandle()) {
        pauseCommitted = true;
        rollback_ = false;
    }
}

bool resumeI2c()
{
    const auto owner = pauseOwner.load();
    if (!owner || owner != xTaskGetCurrentTaskHandle() || !pauseCommitted)
        return false;
    pauseCommitted = false;
    pauseOwner.store(nullptr);
    return true;
}

I2cStatus approveI2c(int controller, bool enabled, int sda, int scl, uint32_t clockHz)
{
    if (!enabled)
        return I2cStatus::Disabled;
    if (!supported(controller))
        return I2cStatus::Unsupported;
    if (!validPins(controller, sda, scl))
        return I2cStatus::InvalidPins;

    I2cLease lock;
    const auto taken = lock.take(controller, 0);
    if (taken != I2cStatus::Ready)
        return taken;

    auto &owner = *lock.owner_;
    if (hasApproval(owner)) {
        if (!samePins(owner.approved, sda, scl))
            return I2cStatus::PinConflict;
        return startApproved(owner);
    }

    // Approvals are serial in setup; reserve the pins for this boot even if
    // initialization fails. Different controllers cannot retry overlapping
    // pairs later, so no inter-controller lock is needed.
    for (const auto &other : owners) {
        if (&other != &owner && overlaps(other.approved, sda, scl))
            return I2cStatus::PinConflict;
    }

    owner.approved = {static_cast<int8_t>(sda), static_cast<int8_t>(scl), clockHz};
    return startApproved(owner);
}

uint64_t approvedI2cPins()
{
    uint64_t mask = 0;
    for (const auto &owner : owners) {
        mask |= pinMask(owner.approved.sda) | pinMask(owner.approved.scl);
    }
    return mask;
}

I2cStatus recoverI2c(int controller, uint32_t timeoutMs)
{
    I2cLease lock;
    const auto taken = lock.take(controller, timeoutMs, I2cLease::Access::Power);
    if (taken != I2cStatus::Ready)
        return taken;
    auto &owner = *lock.owner_;
    if (!hasApproval(owner))
        return I2cStatus::NotApproved;
    return startApproved(owner);
}

I2cStatus i2cRecoveryStatus(int controller)
{
    I2cLease lock;
    const auto taken = lock.take(controller, 0, I2cLease::Access::Power);
    if (taken != I2cStatus::Ready)
        return taken;
    const auto &owner = *lock.owner_;
    if (!hasApproval(owner))
        return I2cStatus::NotApproved;
    const auto state = owner.lifecycle.state();
    if (state == I2cState::Ready)
        return I2cStatus::Ready;
    if (state == I2cState::Unverified)
        return I2cStatus::HardwareUnverified;
    return I2cStatus::RecoveryRequired;
}

I2cStatus I2cLease::take(int controller, uint32_t timeoutMs, Access access)
{
    if (!supported(controller))
        return I2cStatus::Unsupported;
    auto &owner = owners[controller];
    if (!owner.mutex)
        return I2cStatus::MutexUnavailable;

    const auto task = xTaskGetCurrentTaskHandle();
    const bool power = access == Access::Power;
    if (!admissionAllowed(task, power))
        return I2cStatus::Paused;
    for (const auto &other : owners) {
        if (other.mutex && xSemaphoreGetMutexHolder(other.mutex) == task)
            return I2cStatus::NestedLease;
    }

    if (xSemaphoreTake(owner.mutex, pdMS_TO_TICKS(timeoutMs)) != pdTRUE)
        return admissionAllowed(task, power) ? I2cStatus::Busy : I2cStatus::Paused;
    owner_ = &owner;
    if (!admissionAllowed(task, power)) {
        release();
        return I2cStatus::Paused;
    }
    return I2cStatus::Ready;
}

void I2cLease::acquire(int controller, uint32_t timeoutMs, bool checkPins, int sda, int scl,
                       Access access)
{
    if (!supported(controller)) {
        status_ = I2cStatus::Unsupported;
        return;
    }
    if (checkPins && !validPins(controller, sda, scl)) {
        status_ = I2cStatus::InvalidPins;
        return;
    }
    status_ = take(controller, timeoutMs, access);
    if (status_ != I2cStatus::Ready)
        return;

    if (!hasApproval(*owner_))
        status_ = I2cStatus::NotApproved;
    else if (checkPins && !samePins(owner_->approved, sda, scl))
        status_ = I2cStatus::PinConflict;
    else if (owner_->lifecycle.state() == I2cState::Ready)
        status_ = verifyReady(*owner_, observe(*owner_, owner_->approved));
    else if (owner_->lifecycle.state() == I2cState::Unverified)
        status_ = I2cStatus::HardwareUnverified;
    else
        status_ = I2cStatus::RecoveryRequired;

    if (status_ != I2cStatus::Ready)
        release();
}

I2cLease::I2cLease(int controller, uint32_t timeoutMs)
{
    acquire(controller, timeoutMs, false, 0, 0);
}

I2cLease::I2cLease(int controller, uint32_t timeoutMs, Access access)
{
    acquire(controller, timeoutMs, false, 0, 0, access);
}

I2cLease::I2cLease(int controller, uint32_t timeoutMs, bool enabled, int sda, int scl)
{
    if (!enabled)
        status_ = I2cStatus::Disabled;
    else
        acquire(controller, timeoutMs, true, sda, scl);
}

TwoWire *I2cLease::wire() const
{
    if (status_ != I2cStatus::Ready || !owner_ ||
        xSemaphoreGetMutexHolder(owner_->mutex) != xTaskGetCurrentTaskHandle())
        return nullptr;
    return owner_->wire;
}

uint32_t I2cLease::startupClockHz() const
{
    return wire() ? owner_->lifecycle.snapshot().active.clockHz : 0;
}

uint32_t I2cLease::generation() const
{
    return wire() ? owner_->lifecycle.generation() : 0;
}

void I2cLease::release()
{
    if (!owner_)
        return;
    if (xSemaphoreGetMutexHolder(owner_->mutex) != xTaskGetCurrentTaskHandle() ||
        xSemaphoreGive(owner_->mutex) != pdTRUE)
        std::abort();
    owner_ = nullptr;
}

I2cLease::~I2cLease()
{
    release();
}

} // namespace fw::bus
