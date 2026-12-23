#pragma once

#include "bus/serial_route.h"
#include "core/fsm.h"

namespace fw::bus {

enum class UartUse : uint8_t { None, Terminal, Gnss, Modbus, External, Conflict };

// Only enabled, resolved routes are included. Disabled routes are left empty.
struct RequestedSerialRoutes {
    SerialEndpoint at = SerialEndpoint::Disabled;
    SerialEndpoint tnc = SerialEndpoint::Disabled;
    SerialEndpoint gnss = SerialEndpoint::Disabled;
    SerialEndpoint modbus = SerialEndpoint::Disabled;
    SerialEndpoint external = SerialEndpoint::Disabled;
};

UartUse requestedUse(SerialEndpoint endpoint, const RequestedSerialRoutes &routes) noexcept;

struct UartPins {
    int8_t rx = -1;
    int8_t tx = -1;
    int8_t aux = -1; // Reset line in the profile of an external port; DE in an external pin claim.
};

bool validPins(UartPins pins) noexcept;
bool pinOverlaps(int8_t pin, UartPins pins) noexcept;
bool pinsOverlap(UartPins a, UartPins b) noexcept;

struct UartProfile {
    UartPins pins;
    uint32_t baud = 0;
};

struct UartReservation {
    UartUse use = UartUse::None;
    UartProfile profile;
};

bool validProfile(const UartReservation &request) noexcept;

enum class UartHardwareState : uint8_t { Stopped, Running, Unknown };

// Observe the controller's approved mapping independently of the new request.
// Running means the caller verified driver identity, ownership and mapping.
// The effective baud is the HAL readback, which may differ from the request.
// Stopped means safe to start the approved profile, including pin admission.
// Unknown means verification was insufficient for the observed endpoint.
struct UartObservation {
    SerialEndpoint endpoint = SerialEndpoint::Unsupported;
    UartHardwareState state = UartHardwareState::Unknown;
    UartPins pins;
    uint32_t baud = 0;
};

struct UartBorrowRequest {
    SerialRole role = SerialRole::At;
    SerialEndpoint endpoint = SerialEndpoint::Disabled;
    UartUse selectedUse = UartUse::None;
    UartProfile profile;
    UartDirection direction = UartDirection::Rx;
};

enum class UartState : uint8_t { Closed, Reserved, Starting, Ready, Failed, Unverified };
enum class UartEvent : uint8_t { Initial, Reserve, RequestStart, BeginResult, Borrow };
enum class UartReason : uint8_t {
    Initial, InvalidEndpoint, InvalidProfile, RoleConflict, ProfileMismatch,
    Reserved, StartRequested, StartInProgress, AlreadyReady, HardwareUnverified,
    DriverLost, BeginSucceeded, BeginFailed, NoStartPending, NotReady,
    DirectionUnavailable, Allowed
};

struct UartSnapshot {
    fsm::Snapshot<UartState, UartEvent, UartReason> lifecycle;
    SerialEndpoint endpoint;
    UartReservation reservation;
    UartProfile active; // Verified effective profile, populated only while Ready.
};

// One instance per physical controller. The owner serializes metadata access,
// checks all pin claims before reserve, performs HAL outside its metadata lock,
// and reports the result before admitting I/O. It must also exclude active I/O
// before an explicit retry. A reservation lasts until the next cold boot.
class UartPolicy {
public:
    constexpr explicit UartPolicy(SerialEndpoint endpoint, uint32_t nowMs = 0) noexcept
        : machine_(UartState::Closed, UartEvent::Initial, UartReason::Initial, nowMs), endpoint_(endpoint) {}

    constexpr UartState state() const noexcept { return machine_.state(); }
    UartSnapshot snapshot() const noexcept;

    // Reserve before any hardware action. The external port must be reserved before ordinary
    // UARTs. Conflict is never reserved. Repeated identical reservations are safe.
    fsm::Outcome reserve(const UartReservation &request, uint32_t nowMs) noexcept;

    // Start hardware only on Changed with state() == Starting. The reservation
    // must match exactly. Never supersede or overlap an outstanding start.
    // Report completion synchronously once per grant, before requesting another.
    // An observation of this controller can withdraw Ready even for a bad request.
    fsm::Outcome requestStart(const UartReservation &request, const UartObservation &observed,
                              uint32_t nowMs) noexcept;
    fsm::Outcome finishStart(bool beginOk, const UartObservation &observed, uint32_t nowMs) noexcept;

    // Grant one HardwareSerial stream use. The first borrower of an unclaimed
    // port must match the sole selected group in the current settings snapshot.
    // Successful repeated borrows need no FSM dispatch. The external port is never a stream.
    // A lost or unverified approved mapping takes precedence over request errors.
    UartReason borrow(const UartBorrowRequest &request, const UartObservation &observed,
                      uint32_t nowMs) noexcept;

private:
    using Decision = fsm::Decision<UartState, UartReason>;

    UartReason reservationReason(const UartReservation &request) const noexcept;
    bool runningMatches(const UartObservation &observed) const noexcept;
    Decision lostMapping(const UartObservation &observed) const noexcept;

    fsm::Machine<UartState, UartEvent, UartReason> machine_;
    const SerialEndpoint endpoint_;
    UartReservation reservation_;
    uint32_t activeBaud_ = 0;
};

} // namespace fw::bus
