#pragma once

#include "bus/i2c.h"

#include <cstddef>
#include <cstdint>

namespace fw::bus {

// Value binding to a physical controller and a non-reserved 7-bit address.
// No hardware is accessed until a transaction or vendor lease is acquired.
class I2cDevice {
public:
    constexpr I2cDevice() = default;

    // Use the board's approved boot mapping.
    static constexpr I2cDevice approved(int controller, int address)
    {
        if (!validIdentity(controller, address))
            return {};
        return {Mapping::Board, controller, address, -1, -1};
    }

    // Board device that is needed on the way into sleep and back: the PMU, and the panel
    // that is switched off. Admission during a pause is reserved for the task that owns the gate.
    static constexpr I2cDevice power(int controller, int address)
    {
        if (!validIdentity(controller, address))
            return {};
        return {Mapping::Power, controller, address, -1, -1};
    }

    // Copy a settings snapshot. Each acquisition checks it against the owner.
    static constexpr I2cDevice requested(int controller, int address, bool enabled, int sda, int scl)
    {
        if (!validIdentity(controller, address))
            return {};
        if (!enabled)
            return {Mapping::Disabled, controller, address, -1, -1};
        if (!representable(sda) || !representable(scl))
            return {};
        return {Mapping::Requested, controller, address, sda, scl};
    }

    // A syntactically valid binding can still be disabled or unavailable.
    constexpr bool isBound() const { return mapping_ != Mapping::Unbound; }

private:
    friend class I2cTransaction;
    friend class I2cVendorLease;

    enum class Mapping : uint8_t { Unbound, Board, Requested, Disabled, Power };

    static constexpr bool representable(int value) { return value >= 0 && value <= INT8_MAX; }
    static constexpr bool validIdentity(int controller, int address)
    {
        return representable(controller) && address >= 0x08 && address <= 0x77;
    }

    constexpr I2cDevice(Mapping mapping, int controller, int address, int sda, int scl)
        : mapping_(mapping), controller_(static_cast<int8_t>(controller)),
          address_(static_cast<uint8_t>(address)), sda_(static_cast<int8_t>(sda)),
          scl_(static_cast<int8_t>(scl)) {}

    I2cLease acquire(uint32_t timeoutMs) const;

    Mapping mapping_ = Mapping::Unbound;
    int8_t controller_ = -1;
    uint8_t address_ = 0;
    int8_t sda_ = -1;
    int8_t scl_ = -1;
};

// Task-local device access. Hold one transaction through a complete
// read-modify-write operation, and release it before unrelated work or waits.
class I2cTransaction {
public:
    static constexpr size_t maxRegisterBytes = 7;
    static constexpr size_t maxTransferBytes = maxRegisterBytes + 1;

    I2cTransaction(I2cDevice device, uint32_t timeoutMs);

    // Status describes lease acquisition, including Disabled for an unbound
    // device. Check each transfer's return value independently.
    I2cStatus status() const { return lease_.status(); }
    explicit operator bool() const { return static_cast<bool>(lease_); }
    uint32_t generation() const { return lease_.generation(); }

    // Combined register pointer write, repeated START and read. On failure the
    // caller's buffer is unchanged. Both operations accept 1..7 data bytes.
    bool readRegs(uint8_t reg, uint8_t *data, size_t length);
    // Write the register pointer and payload followed by STOP.
    bool writeRegs(uint8_t reg, const uint8_t *data, size_t length);

    // Address-only write followed by STOP.
    bool probe();
    // Separate transfers followed by STOP. Each accepts 1..8 data bytes.
    bool send(const uint8_t *data, size_t length);
    // On failure the caller's buffer is unchanged.
    bool receive(uint8_t *data, size_t length);

private:
    I2cLease lease_;
    int8_t controller_;
    uint8_t address_;
};

// Bridge for external libraries that require a Wire pointer. Use this only
// during a vendor call, including initialization and any receive-buffer reads.
class I2cVendorLease {
public:
    I2cVendorLease(I2cDevice device, uint32_t timeoutMs);

    I2cStatus status() const { return lease_.status(); }
    explicit operator bool() const { return static_cast<bool>(lease_); }
    uint32_t generation() const { return lease_.generation(); }
    TwoWire *wire() const { return lease_.wire(); }
    uint8_t address() const { return wire() ? address_ : 0; }

private:
    I2cLease lease_;
    uint8_t address_;
};

} // namespace fw::bus
