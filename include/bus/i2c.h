#pragma once

#include <cstdint>

class TwoWire;

namespace fw::bus {

enum class I2cStatus : uint8_t {
    Ready,
    Disabled,
    Unsupported,
    InvalidPins,
    MutexUnavailable,
    Busy,
    NestedLease,
    NotApproved,
    PinConflict,
    HardwareUnverified,
    BusLost,
    BeginFailed,
    RecoveryRequired,
    Paused
};

// Setup only, before any tasks use I2C. The first approved pin pair and
// startup clock for a controller remain fixed for the rest of this boot.
bool initializeI2cOwners();
I2cStatus approveI2c(int controller, bool enabled, int sda, int scl, uint32_t clockHz);
// Read-only setup result. Includes approved pairs even if the hardware could
// not start. Call after boot approvals, before other tasks use I2C.
uint64_t approvedI2cPins();

// Serialized board owner only. Attempt at most one start of the approved
// mapping per request. The board schedules and limits recovery attempts.
I2cStatus recoverI2c(int controller, uint32_t timeoutMs);
// Advisory lifecycle status under a nonblocking lease. Does not observe
// hardware or start the bus. The board decides when to retry recovery.
I2cStatus i2cRecoveryStatus(int controller);

// Task-local gate for the power loop. Never holds a controller mutex after
// construction. A failed pause leaves existing admission unchanged.
class I2cPause {
public:
    I2cPause();
    ~I2cPause();

    I2cPause(const I2cPause &) = delete;
    I2cPause &operator=(const I2cPause &) = delete;
    I2cPause(I2cPause &&) = delete;
    I2cPause &operator=(I2cPause &&) = delete;

    I2cStatus status() const { return status_; }
    explicit operator bool() const { return status_ == I2cStatus::Ready; }
    void commit();

private:
    I2cStatus status_ = I2cStatus::MutexUnavailable;
    bool rollback_ = false;
};

// Only the task that committed the pause may reopen admission.
bool resumeI2c();

struct I2cOwner;

// HAL adapters in task context only. Acquisition never starts the physical
// controller. Hold this lease through the complete driver transaction,
// including initialization and reads of the Wire receive buffer. Do not nest
// leases or retain the Wire pointer for use outside a lease. Drivers retaining
// that pointer must still acquire the matching lease for each transaction.
class I2cLease {
public:
    // Board consumer using the approved boot mapping.
    I2cLease(int controller, uint32_t timeoutMs);
    // Consumer with a requested mapping from its settings snapshot.
    I2cLease(int controller, uint32_t timeoutMs, bool enabled, int sda, int scl);
    ~I2cLease();

    I2cLease(const I2cLease &) = delete;
    I2cLease &operator=(const I2cLease &) = delete;
    I2cLease(I2cLease &&) = delete;
    I2cLease &operator=(I2cLease &&) = delete;

    I2cStatus status() const { return status_; }
    explicit operator bool() const { return wire() != nullptr; }
    TwoWire *wire() const;
    // Report the HAL clock observed at startup (zero if unavailable).
    uint32_t startupClockHz() const;
    // Verified controller start generation (zero if this lease cannot be
    // used). Changes only after a successful new master start.
    uint32_t generation() const;

private:
    friend class I2cPause;
    friend class I2cDevice;
    friend I2cStatus approveI2c(int, bool, int, int, uint32_t);
    friend I2cStatus recoverI2c(int, uint32_t);
    friend I2cStatus i2cRecoveryStatus(int);
    enum class Access : uint8_t { Ordinary, Power };
    I2cLease() = default;
    I2cLease(int controller, uint32_t timeoutMs, Access access);
    I2cStatus take(int controller, uint32_t timeoutMs, Access access = Access::Ordinary);
    void acquire(int controller, uint32_t timeoutMs, bool checkPins, int sda, int scl,
                 Access access = Access::Ordinary);
    void release();

    I2cOwner *owner_ = nullptr;
    I2cStatus status_ = I2cStatus::MutexUnavailable;
};

} // namespace fw::bus
