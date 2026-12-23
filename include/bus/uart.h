#pragma once

#include "bus/serial_route.h"
#include "config/serial_settings.h"

class Stream;

namespace fw::bus {

enum class SerialStatus : uint8_t {
    Ready, Disabled, Unsupported, Conflict, PendingReboot, NotReady,
    InvalidProfile, DirectionUnavailable
};

// A port that a driver outside this bus owns, such as the one of a network stack. The
// pins are admitted while they are unused or already bound to that driver.
struct ExternalUart {
    int8_t rx = -1;
    int8_t tx = -1;
    int8_t aux = -1; // A GPIO that the driver keeps, such as a reset line.
    uint32_t baud = 0;
    int rxType = 0; // The peripheral_bus_type_t of each pin once the driver has it.
    int txType = 0;
    const void *driver = nullptr; // Its instance in the peripheral manager.
    const char *auxTag = nullptr; // What the driver calls the GPIO it keeps.
    // reserveExternalUart() with a driver in the build, else nullptr: nothing is reserved
    // and, as no one names it, the step is left out of the image.
    void (*reserve)(int controller, const ExternalUart &, uint32_t nowMs) = nullptr;
};

// Only for ExternalUart::reserve. initializeUarts() calls it before the other ports take pins.
void reserveExternalUart(int controller, const ExternalUart &, uint32_t nowMs);

struct SerialPort {
    Stream *stream = nullptr;
    SerialEndpoint endpoint = SerialEndpoint::Disabled;
    SerialStatus status = SerialStatus::Disabled;
    uint32_t effectiveBaud = 0;

    explicit operator bool() const { return stream != nullptr; }
};

// Setup only, before starting serial consumers. Reservations last until reboot. The port
// of an external driver is reserved first, and no other user gets its controller.
void initializeUarts(const settings::SerialSettings &, uint64_t reservedPins, ExternalUart = {});

// Called by the external driver before teardown and again with requireStopped before it
// takes the pins. The driver serializes its own operations.
bool externalUartApproved(int controller, ExternalUart wiring, bool requireStopped = false);

// A stream may be used for one burst or frame; never cache it across settings
// changes. The external port and Modbus have dedicated access paths.
SerialPort serialPort(const settings::SerialSettings &, SerialRole, UartDirection);
SerialPort prepareGnssUart(const settings::SerialSettings &);

// Legacy diagnostic output and taskSerial startup timeout. Both respect the
// terminal reservation, or use the separate USB CDC endpoint.
Stream *consoleStream();
void initializeTerminalTimeout(const settings::SerialSettings &);

// Boot-lifetime pin claims for an owner that serializes access to its own set.
// Reserve adds pins atomically; release removes only pins held by this set.
// The owner must explicitly release pins after relinquishing the hardware.
class UartPinSet {
public:
    constexpr UartPinSet() = default;
    UartPinSet(const UartPinSet &) = delete;
    UartPinSet &operator=(const UartPinSet &) = delete;
    UartPinSet(UartPinSet &&) = delete;
    UartPinSet &operator=(UartPinSet &&) = delete;

    bool reserve(uint64_t pins);
    void release(uint64_t pins);
    constexpr uint64_t mask() const { return pins_; }

private:
    uint64_t pins_ = 0;
};

// Temporary non-UART pin use. Hold through admission, I/O and cleanup.
// The caller is responsible for board restrictions and actual pin ownership.
class UartPinExclusion {
public:
    explicit UartPinExclusion(uint64_t pins);
    ~UartPinExclusion();
    UartPinExclusion(const UartPinExclusion &) = delete;
    UartPinExclusion &operator=(const UartPinExclusion &) = delete;
    UartPinExclusion(UartPinExclusion &&) = delete;
    UartPinExclusion &operator=(UartPinExclusion &&) = delete;

    explicit operator bool() const { return pins_.mask() != 0; }

private:
    UartPinSet pins_;
};

// One ModbusMaster, one transaction. Hold through response and result copy.
class ModbusLease {
public:
    ModbusLease(const settings::SerialSettings &, int de);
    ~ModbusLease();
    ModbusLease(const ModbusLease &) = delete;
    ModbusLease &operator=(const ModbusLease &) = delete;
    ModbusLease(ModbusLease &&) = delete;
    ModbusLease &operator=(ModbusLease &&) = delete;

    explicit operator bool() const { return stream_ != nullptr; }
    Stream *stream() const { return stream_; }
    int de() const { return de_; }
    void setTransmit(bool);

private:
    Stream *stream_ = nullptr;
    int8_t de_ = -1;
};

} // namespace fw::bus
