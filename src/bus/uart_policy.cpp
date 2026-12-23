#include "uart_policy.h"

namespace fw::bus {
namespace {

constexpr bool physicalUart(SerialEndpoint endpoint) noexcept
{
    switch (endpoint) {
    case SerialEndpoint::Uart0:
    case SerialEndpoint::Uart1:
    case SerialEndpoint::Uart2:
        return true;
    default:
        return false;
    }
}

constexpr UartUse roleUse(SerialRole role) noexcept
{
    switch (role) {
    case SerialRole::At:
    case SerialRole::Tnc:
        return UartUse::Terminal;
    case SerialRole::Gnss:
        return UartUse::Gnss;
    case SerialRole::Modbus:
        return UartUse::Modbus;
    case SerialRole::External:
        return UartUse::External;
    }
    return UartUse::None;
}

constexpr bool samePins(UartPins a, UartPins b) noexcept
{
    return a.rx == b.rx && a.tx == b.tx && a.aux == b.aux;
}

constexpr bool sameProfile(UartProfile a, UartProfile b) noexcept
{
    return samePins(a.pins, b.pins) && a.baud == b.baud;
}

constexpr bool hasBoth(UartPins pins) noexcept
{
    return pins.rx >= 0 && pins.tx >= 0;
}

constexpr bool hasDirection(UartPins pins, UartDirection direction) noexcept
{
    switch (direction) {
    case UartDirection::Rx: return pins.rx >= 0;
    case UartDirection::Tx: return pins.tx >= 0;
    case UartDirection::RxTx: return hasBoth(pins);
    }
    return false;
}

} // namespace

UartUse requestedUse(SerialEndpoint endpoint, const RequestedSerialRoutes &routes) noexcept
{
    if (!physicalUart(endpoint))
        return UartUse::None;
    if (routes.external == endpoint)
        return UartUse::External;

    const bool terminal = routes.at == endpoint || routes.tnc == endpoint;
    const bool gnss = routes.gnss == endpoint;
    const bool modbus = routes.modbus == endpoint;
    if (static_cast<int>(terminal) + static_cast<int>(gnss) + static_cast<int>(modbus) > 1)
        return UartUse::Conflict;
    if (terminal)
        return UartUse::Terminal;
    if (gnss)
        return UartUse::Gnss;
    if (modbus)
        return UartUse::Modbus;
    return UartUse::None;
}

bool pinOverlaps(int8_t pin, UartPins pins) noexcept
{
    return pin >= 0 && (pin == pins.rx || pin == pins.tx || pin == pins.aux);
}

bool pinsOverlap(UartPins a, UartPins b) noexcept
{
    return pinOverlaps(a.rx, b) || pinOverlaps(a.tx, b) || pinOverlaps(a.aux, b);
}

bool validPins(UartPins pins) noexcept
{
    return pins.rx >= -1 && pins.tx >= -1 && pins.aux >= -1 &&
           !pinOverlaps(pins.rx, {-1, pins.tx, pins.aux}) &&
           !pinOverlaps(pins.tx, {-1, -1, pins.aux});
}

bool validProfile(const UartReservation &request) noexcept
{
    const auto pins = request.profile.pins;
    if (!validPins(pins) || (pins.rx == -1 && pins.tx == -1))
        return false;
    switch (request.use) {
    case UartUse::External:
        return hasBoth(pins);
    case UartUse::Modbus:
        return hasBoth(pins) && pins.aux == -1;
    case UartUse::None:
    case UartUse::Terminal:
    case UartUse::Gnss:
        return pins.aux == -1;
    case UartUse::Conflict:
        return false;
    }
    return false;
}

UartSnapshot UartPolicy::snapshot() const noexcept
{
    UartProfile active;
    if (state() == UartState::Ready)
        active = {reservation_.profile.pins, activeBaud_};
    return {machine_.snapshot(), endpoint_, reservation_, active};
}

UartReason UartPolicy::reservationReason(const UartReservation &request) const noexcept
{
    if (!physicalUart(endpoint_))
        return UartReason::InvalidEndpoint;
    if (request.use == UartUse::Conflict)
        return UartReason::RoleConflict;
    if (!validProfile(request))
        return UartReason::InvalidProfile;
    if (state() == UartState::Closed)
        return UartReason::Allowed;
    if (request.use != reservation_.use)
        return UartReason::RoleConflict;
    if (!sameProfile(request.profile, reservation_.profile))
        return UartReason::ProfileMismatch;
    return UartReason::Allowed;
}

bool UartPolicy::runningMatches(const UartObservation &observed) const noexcept
{
    return observed.endpoint == endpoint_ && observed.state == UartHardwareState::Running &&
           samePins(observed.pins, reservation_.profile.pins) && observed.baud != 0 &&
           observed.baud == activeBaud_;
}

UartPolicy::Decision UartPolicy::lostMapping(const UartObservation &observed) const noexcept
{
    if (observed.endpoint == endpoint_ && observed.state == UartHardwareState::Stopped)
        return Decision::transition(UartState::Failed, UartReason::DriverLost);
    return Decision::transition(UartState::Unverified, UartReason::HardwareUnverified);
}

fsm::Outcome UartPolicy::reserve(const UartReservation &request, uint32_t nowMs) noexcept
{
    return machine_.dispatch(UartEvent::Reserve, nowMs,
        [&](UartState current, UartEvent) {
            const auto reason = reservationReason(request);
            if (reason != UartReason::Allowed)
                return Decision::reject(reason);
            if (current == UartState::Closed)
                return Decision::transition(UartState::Reserved, UartReason::Reserved);
            return Decision::unchanged(UartReason::Reserved);
        }, fsm::NoHook{},
        [&](UartState, UartState, UartEvent) { reservation_ = request; });
}

fsm::Outcome UartPolicy::requestStart(const UartReservation &request, const UartObservation &observed,
                                     uint32_t nowMs) noexcept
{
    return machine_.dispatch(UartEvent::RequestStart, nowMs,
        [&](UartState current, UartEvent) {
            if (observed.endpoint != endpoint_)
                return Decision::reject(UartReason::InvalidEndpoint);
            const auto reason = reservationReason(request);
            const bool stopped = observed.state == UartHardwareState::Stopped;
            if (current == UartState::Ready && !runningMatches(observed)) {
                if (stopped && reason == UartReason::Allowed)
                    return Decision::transition(UartState::Starting, UartReason::StartRequested);
                return lostMapping(observed);
            }
            if (reason != UartReason::Allowed)
                return Decision::reject(reason);
            switch (current) {
            case UartState::Closed:
                return Decision::reject(UartReason::NotReady);
            case UartState::Starting:
                return Decision::defer(UartReason::StartInProgress);
            case UartState::Ready:
                return Decision::unchanged(UartReason::AlreadyReady);
            case UartState::Reserved:
            case UartState::Failed:
            case UartState::Unverified:
                if (stopped)
                    return Decision::transition(UartState::Starting, UartReason::StartRequested);
                if (current == UartState::Unverified)
                    return Decision::reject(UartReason::HardwareUnverified);
                return Decision::transition(UartState::Unverified, UartReason::HardwareUnverified);
            }
            return Decision::reject(UartReason::HardwareUnverified);
        }, fsm::NoHook{},
        [&](UartState, UartState, UartEvent) { activeBaud_ = 0; });
}

fsm::Outcome UartPolicy::finishStart(bool beginOk, const UartObservation &observed, uint32_t nowMs) noexcept
{
    return machine_.dispatch(UartEvent::BeginResult, nowMs,
        [&](UartState current, UartEvent) {
            if (current != UartState::Starting)
                return Decision::reject(UartReason::NoStartPending);
            if (observed.endpoint == endpoint_) {
                if (beginOk && observed.state == UartHardwareState::Running && observed.baud != 0 &&
                    samePins(observed.pins, reservation_.profile.pins))
                    return Decision::transition(UartState::Ready, UartReason::BeginSucceeded);
                if (observed.state == UartHardwareState::Stopped)
                    return Decision::transition(UartState::Failed, UartReason::BeginFailed);
            }
            return Decision::transition(UartState::Unverified, UartReason::HardwareUnverified);
        }, fsm::NoHook{},
        [&](UartState, UartState next, UartEvent) { activeBaud_ = next == UartState::Ready ? observed.baud : 0; });
}

UartReason UartPolicy::borrow(const UartBorrowRequest &request, const UartObservation &observed,
                             uint32_t nowMs) noexcept
{
    if (!physicalUart(endpoint_) || observed.endpoint != endpoint_)
        return UartReason::InvalidEndpoint;
    if (state() == UartState::Ready && !runningMatches(observed)) {
        machine_.dispatch(UartEvent::Borrow, nowMs,
            [&](UartState, UartEvent) { return lostMapping(observed); }, fsm::NoHook{},
            [&](UartState, UartState, UartEvent) { activeBaud_ = 0; });
        return machine_.snapshot().reason;
    }
    if (request.endpoint != endpoint_)
        return UartReason::InvalidEndpoint;
    const UartUse use = roleUse(request.role);
    if (use == UartUse::None || use == UartUse::External)
        return UartReason::RoleConflict;
    if (state() != UartState::Ready)
        return UartReason::NotReady;
    const UartUse allowed = reservation_.use == UartUse::None ? request.selectedUse : reservation_.use;
    if (use != allowed)
        return UartReason::RoleConflict;
    if (!sameProfile(request.profile, reservation_.profile))
        return UartReason::ProfileMismatch;
    const auto pins = reservation_.profile.pins;
    if (!hasDirection(pins, request.direction) ||
        (reservation_.use == UartUse::None && !validProfile({use, reservation_.profile})))
        return UartReason::DirectionUnavailable;
    if (reservation_.use == UartUse::None)
        reservation_.use = use;
    return UartReason::Allowed;
}

} // namespace fw::bus
