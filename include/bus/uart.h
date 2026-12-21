#pragma once

#include "bus/serial_route.h"
#include "config/serial_settings.h"

class Stream;

namespace fw::bus {

enum class SerialStatus : uint8_t {
    Ready, Disabled, Unsupported, Conflict, PendingReboot, NotReady,
    InvalidProfile, DirectionUnavailable
};

struct PppWiring {
    int8_t rx = -1;
    int8_t tx = -1;
    int8_t reset = -1;
    uint32_t baud = 0;
};

struct SerialPort {
    Stream *stream = nullptr;
    SerialEndpoint endpoint = SerialEndpoint::Disabled;
    SerialStatus status = SerialStatus::Disabled;
    uint32_t effectiveBaud = 0;

    explicit operator bool() const { return stream != nullptr; }
};

// Setup only, before starting serial consumers. Reservations last until reboot.
void initializeUarts(const settings::SerialSettings &, uint64_t reservedPins, PppWiring = {});

// Called by the PPP owner before teardown and again with requireStopped before
// reset, setPins and begin. The network task serializes its own modem operations.
bool pppWiringApproved(int controller, PppWiring wiring, bool requireStopped = false);

// A stream may be used for one burst or frame; never cache it across settings
// changes. PPP and Modbus have dedicated access paths.
SerialPort serialPort(const settings::SerialSettings &, SerialRole, UartDirection);
SerialPort prepareGnssUart(const settings::SerialSettings &);

// Legacy diagnostic output and taskSerial startup timeout. Both respect the
// terminal reservation, or use the separate USB CDC endpoint.
Stream *consoleStream();
void initializeTerminalTimeout(const settings::SerialSettings &);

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

    explicit operator bool() const { return pins_ != 0; }

private:
    uint64_t pins_ = 0;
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
