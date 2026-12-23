#include "uart_policy.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>

using namespace fw::bus;
using fw::fsm::Outcome;

namespace {

constexpr auto uart0 = SerialEndpoint::Uart0;
constexpr auto uart1 = SerialEndpoint::Uart1;
constexpr auto uart2 = SerialEndpoint::Uart2;
constexpr UartProfile serialProfile{{5, 6, -1}, 9600};
constexpr UartReservation terminal{UartUse::Terminal, serialProfile};
constexpr UartReservation unclaimed{UartUse::None, serialProfile};
constexpr UartObservation stopped(SerialEndpoint endpoint)
{
    return {endpoint, UartHardwareState::Stopped, {}, 0};
}
constexpr UartObservation running(SerialEndpoint endpoint, UartProfile profile, uint32_t baud)
{
    return {endpoint, UartHardwareState::Running, profile.pins, baud};
}

UartBorrowRequest request(SerialRole role, UartUse selected, UartDirection direction,
                          UartProfile profile = serialProfile, SerialEndpoint endpoint = uart1)
{
    return {role, endpoint, selected, profile, direction};
}

void open(UartPolicy &policy, const UartReservation &reservation, SerialEndpoint endpoint,
          uint32_t actualBaud)
{
    assert(policy.reserve(reservation, 1) == Outcome::Changed);
    assert(policy.state() == UartState::Reserved);
    assert(policy.requestStart(reservation, stopped(endpoint), 2) == Outcome::Changed);
    assert(policy.state() == UartState::Starting);
    assert(policy.finishStart(true, running(endpoint, reservation.profile, actualBaud), 3) == Outcome::Changed);
    assert(policy.state() == UartState::Ready);
}

void routes()
{
    constexpr SerialTraits noUsb{3, 3, false};
    constexpr SerialTraits usb{3, 2, true};
    RequestedSerialRoutes routes;
    routes.at = resolveSerialRoute(SerialRole::At, 4, noUsb);
    routes.tnc = resolveSerialRoute(SerialRole::Tnc, 1, noUsb);
    routes.gnss = resolveSerialRoute(SerialRole::Gnss, 2, noUsb);
    routes.modbus = resolveSerialRoute(SerialRole::Modbus, 3, usb);
    assert(requestedUse(uart0, routes) == UartUse::Terminal);
    assert(requestedUse(uart1, routes) == UartUse::Gnss);
    assert(requestedUse(uart2, routes) == UartUse::None);
    routes.modbus = resolveSerialRoute(SerialRole::Modbus, 2, usb);
    assert(requestedUse(uart1, routes) == UartUse::Conflict);
    routes.external = resolveSerialRoute(SerialRole::External, 1, usb);
    assert(requestedUse(uart1, routes) == UartUse::External);
    routes.external = resolveSerialRoute(SerialRole::External, 2, usb);
    assert(requestedUse(uart1, routes) == UartUse::Conflict);
    routes.at = resolveSerialRoute(SerialRole::At, 4, usb);
    routes.gnss = resolveSerialRoute(SerialRole::Gnss, 4, usb);
    assert(requestedUse(uart0, routes) == UartUse::Terminal);
    assert(requestedUse(uart1, routes) == UartUse::Modbus);
    for (auto endpoint : {SerialEndpoint::Unsupported, SerialEndpoint::Disabled,
                          SerialEndpoint::UsbCdc, SerialEndpoint::Tcp, static_cast<SerialEndpoint>(255)}) {
        assert(requestedUse(endpoint, routes) == UartUse::None);
        UartPolicy policy(endpoint);
        assert(policy.reserve(terminal, 1) == Outcome::Rejected);
        assert(policy.snapshot().lifecycle.reason == UartReason::InvalidEndpoint);
        assert(policy.state() == UartState::Closed);
    }
}

void sharedTerminal()
{
    UartPolicy policy(uart1);
    const auto observed = running(uart1, serialProfile, 9602);
    open(policy, terminal, uart1, observed.baud);
    assert(policy.snapshot().reservation.profile.baud == 9600);
    assert(policy.snapshot().active.baud == 9602);
    assert(policy.snapshot().lifecycle.sinceMs == 3);
    assert(policy.reserve(terminal, 4) == Outcome::Unchanged);
    assert(policy.requestStart(terminal, observed, 5) == Outcome::Unchanged);
    const auto before = policy.snapshot().lifecycle;
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::RxTx), observed, 6) == UartReason::Allowed);
    assert(policy.borrow(request(SerialRole::Tnc, UartUse::Conflict, UartDirection::Tx), observed, 7) == UartReason::Allowed);
    assert(policy.borrow(request(SerialRole::Gnss, UartUse::Gnss, UartDirection::Rx), observed, 8) == UartReason::RoleConflict);
    assert(policy.snapshot().lifecycle.sinceMs == before.sinceMs);
    assert(policy.snapshot().lifecycle.lastEvent == before.lastEvent);
    assert(policy.snapshot().reservation.use == UartUse::Terminal);
    auto altered = terminal;
    altered.profile.pins.tx = 7;
    assert(policy.reserve(altered, 9) == Outcome::Rejected);
    assert(policy.requestStart(altered, observed, 10) == Outcome::Rejected);
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx, altered.profile), observed, 11) == UartReason::ProfileMismatch);
    altered = terminal;
    altered.profile.baud = 115200;
    assert(policy.requestStart(altered, observed, 12) == Outcome::Rejected);
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx, altered.profile), observed, 13) == UartReason::ProfileMismatch);
    assert(policy.state() == UartState::Ready);
    assert(policy.snapshot().active.pins.tx == 6);
}

void bootConflictAndFirstClaim()
{
    UartPolicy conflict(uart1);
    assert(conflict.reserve({UartUse::Conflict, serialProfile}, 1) == Outcome::Rejected);
    assert(conflict.state() == UartState::Closed);
    assert(conflict.snapshot().reservation.use == UartUse::None);
    open(conflict, terminal, uart1, 9600);

    UartPolicy policy(uart1);
    auto observed = running(uart1, serialProfile, 9600);
    open(policy, unclaimed, uart1, 9600);
    assert(policy.borrow(request(SerialRole::At, UartUse::Conflict, UartDirection::Tx), observed, 4) == UartReason::RoleConflict);
    assert(policy.borrow(request(SerialRole::Gnss, UartUse::None, UartDirection::Rx), observed, 5) == UartReason::RoleConflict);
    assert(policy.snapshot().reservation.use == UartUse::None);
    assert(policy.borrow(request(SerialRole::Gnss, UartUse::Gnss, UartDirection::Rx), observed, 6) == UartReason::Allowed);
    assert(policy.borrow(request(SerialRole::Tnc, UartUse::Terminal, UartDirection::Tx), observed, 7) == UartReason::RoleConflict);
    assert(policy.borrow(request(SerialRole::Gnss, UartUse::Conflict, UartDirection::Rx), observed, 8) == UartReason::Allowed);
    assert(policy.snapshot().reservation.use == UartUse::Gnss);
}

void directions()
{
    constexpr UartProfile rxOnly{{5, -1, -1}, 0};
    constexpr UartProfile txOnly{{-1, 6, -1}, 9600};
    UartPolicy gnss(uart1);
    open(gnss, {UartUse::Gnss, rxOnly}, uart1, 9600);
    const auto rx = running(uart1, rxOnly, 9600);
    assert(gnss.borrow(request(SerialRole::Gnss, UartUse::Gnss, UartDirection::Rx, rxOnly), rx, 4) == UartReason::Allowed);
    assert(gnss.borrow(request(SerialRole::Gnss, UartUse::Gnss, UartDirection::Tx, rxOnly), rx, 5) == UartReason::DirectionUnavailable);
    assert(gnss.borrow(request(SerialRole::Gnss, UartUse::Gnss, UartDirection::RxTx, rxOnly), rx, 6) == UartReason::DirectionUnavailable);
    UartPolicy term(uart1);
    const auto tx = running(uart1, txOnly, 9600);
    open(term, {UartUse::Terminal, txOnly}, uart1, 9600);
    assert(term.borrow(request(SerialRole::Tnc, UartUse::Terminal, UartDirection::Tx, txOnly), tx, 4) == UartReason::Allowed);
    assert(term.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx, txOnly), tx, 5) == UartReason::DirectionUnavailable);
    assert(term.borrow(request(SerialRole::At, UartUse::Terminal, static_cast<UartDirection>(255), txOnly), tx, 6) == UartReason::DirectionUnavailable);
    UartPolicy unknown(uart1);
    open(unknown, {UartUse::None, rxOnly}, uart1, 9600);
    assert(unknown.borrow(request(SerialRole::Modbus, UartUse::Modbus, UartDirection::Rx, rxOnly), rx, 4) == UartReason::DirectionUnavailable);
    assert(unknown.snapshot().reservation.use == UartUse::None);
    UartPolicy implicitTx(uart1);
    const UartReservation gnssRequest{UartUse::Gnss, rxOnly};
    assert(implicitTx.reserve(gnssRequest, 1) == Outcome::Changed);
    assert(implicitTx.requestStart(gnssRequest, stopped(uart1), 2) == Outcome::Changed);
    assert(implicitTx.finishStart(true, running(uart1, serialProfile, 9600), 3) == Outcome::Changed);
    assert(implicitTx.state() == UartState::Unverified);
    assert(implicitTx.snapshot().active.pins.tx == -1);
}

void failuresAndIdentity()
{
    UartPolicy policy(uart1);
    const auto verified = running(uart1, serialProfile, 9600);
    assert(policy.requestStart(terminal, stopped(uart1), 1) == Outcome::Rejected);
    assert(policy.finishStart(true, verified, 2) == Outcome::Rejected);
    assert(policy.reserve(terminal, 3) == Outcome::Changed);
    assert(policy.requestStart(terminal, stopped(uart0), 4) == Outcome::Rejected);
    assert(policy.state() == UartState::Reserved);
    assert(policy.requestStart(terminal, verified, 5) == Outcome::Changed);
    assert(policy.state() == UartState::Unverified);
    assert(policy.requestStart(terminal, stopped(uart1), 6) == Outcome::Changed);
    assert(policy.requestStart(terminal, stopped(uart1), 7) == Outcome::Deferred);
    assert(policy.requestStart({UartUse::Gnss, serialProfile}, stopped(uart1), 7) == Outcome::Rejected);
    assert(policy.state() == UartState::Starting);
    assert(policy.finishStart(false, stopped(uart1), 8) == Outcome::Changed);
    assert(policy.state() == UartState::Failed);
    assert(policy.snapshot().lifecycle.reason == UartReason::BeginFailed);
    assert(policy.snapshot().reservation.use == UartUse::Terminal);
    assert(policy.snapshot().active.baud == 0);
    assert(policy.finishStart(true, verified, 9) == Outcome::Rejected);
    assert(policy.reserve({UartUse::Gnss, serialProfile}, 10) == Outcome::Rejected);
    assert(policy.requestStart(terminal, stopped(uart1), 11) == Outcome::Changed);
    assert(policy.finishStart(false, verified, 12) == Outcome::Changed);
    assert(policy.state() == UartState::Unverified);
    assert(policy.requestStart(terminal, stopped(uart1), 13) == Outcome::Changed);
    assert(policy.finishStart(true, verified, 14) == Outcome::Changed);
    assert(policy.snapshot().active.baud == 9600);
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx, serialProfile, uart0), verified, 15) == UartReason::InvalidEndpoint);
    assert(policy.borrow(request(static_cast<SerialRole>(255), UartUse::Terminal, UartDirection::Rx), verified, 16) == UartReason::RoleConflict);
    assert(policy.state() == UartState::Ready);
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx), stopped(uart1), 17) == UartReason::DriverLost);
    assert(policy.state() == UartState::Failed);
    assert(policy.snapshot().reservation.profile.pins.rx == 5);
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx), verified, 18) == UartReason::NotReady);
    assert(policy.requestStart(terminal, stopped(uart1), 19) == Outcome::Changed);
    assert(policy.finishStart(true, verified, 20) == Outcome::Changed);
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Rx), running(uart1, serialProfile, 9601), 21) == UartReason::HardwareUnverified);
    assert(policy.state() == UartState::Unverified);
    assert(policy.requestStart(terminal, verified, 22) == Outcome::Rejected);
    assert(policy.requestStart(terminal, stopped(uart1), 23) == Outcome::Changed);
    assert(policy.finishStart(true, running(uart0, serialProfile, 9600), 24) == Outcome::Changed);
    assert(policy.state() == UartState::Unverified);
    assert(policy.requestStart(terminal, stopped(uart1), 25) == Outcome::Changed);
    assert(policy.finishStart(true, running(uart1, serialProfile, 0), 26) == Outcome::Changed);
    assert(policy.state() == UartState::Unverified);
    assert(policy.requestStart(terminal, stopped(uart1), 27) == Outcome::Changed);
    assert(policy.finishStart(true, verified, 28) == Outcome::Changed);
    auto shifted = verified;
    shifted.pins.rx = 7;
    assert(policy.borrow(request(SerialRole::Tnc, UartUse::Terminal, UartDirection::Tx), shifted, 29) == UartReason::HardwareUnverified);
    assert(policy.state() == UartState::Unverified);
    assert(policy.snapshot().reservation.profile.pins.rx == 5);
    assert(policy.requestStart(terminal, stopped(uart1), 30) == Outcome::Changed);
    assert(policy.finishStart(true, verified, 31) == Outcome::Changed);
    shifted = verified;
    shifted.state = UartHardwareState::Unknown;
    assert(policy.borrow(request(SerialRole::Tnc, UartUse::Terminal, UartDirection::Tx), shifted, 32) == UartReason::HardwareUnverified);
    assert(policy.state() == UartState::Unverified);
}

void invalidRequestsStillObserveOwner()
{
    constexpr UartProfile changedProfile{{5, 7, -1}, 9600};
    const auto matching = running(uart1, serialProfile, 9600);
    const UartObservation lost[] = {
        stopped(uart1),
        running(uart1, changedProfile, 9600),
        running(uart1, serialProfile, 9601),
        running(uart1, serialProfile, 0),
        {uart1, UartHardwareState::Unknown, serialProfile.pins, 9600}
    };
    const UartBorrowRequest mismatches[] = {
        request(SerialRole::At, UartUse::Terminal, UartDirection::Tx, changedProfile),
        request(SerialRole::Gnss, UartUse::Gnss, UartDirection::Rx),
        request(SerialRole::External, UartUse::External, UartDirection::RxTx),
        request(SerialRole::At, UartUse::Terminal, UartDirection::Tx, serialProfile, uart0),
        request(SerialRole::At, UartUse::Terminal, static_cast<UartDirection>(255))
    };
    const UartReservation wrongReservations[] = {
        {UartUse::Terminal, changedProfile},
        {UartUse::Gnss, serialProfile},
        {UartUse::Terminal, {{-2, 6, -1}, 9600}}
    };
    for (const auto &observed : lost) {
        const bool stopped = observed.state == UartHardwareState::Stopped;
        const auto expectedState = stopped ? UartState::Failed : UartState::Unverified;
        const auto expectedReason = stopped ? UartReason::DriverLost : UartReason::HardwareUnverified;
        for (const auto &mismatch : mismatches) {
            UartPolicy policy(uart1);
            open(policy, terminal, uart1, 9600);
            assert(policy.borrow(mismatch, observed, 4) == expectedReason);
            const auto snap = policy.snapshot();
            assert(snap.lifecycle.state == expectedState);
            assert(snap.lifecycle.reason == expectedReason);
            assert(snap.active.baud == 0);
            assert(snap.reservation.use == UartUse::Terminal && snap.reservation.profile.pins.tx == 6);
            assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Tx), matching, 5) == UartReason::NotReady);
        }
        for (const auto &mismatch : wrongReservations) {
            UartPolicy policy(uart1);
            open(policy, terminal, uart1, 9600);
            assert(policy.requestStart(mismatch, observed, 4) == Outcome::Changed);
            const auto snap = policy.snapshot();
            assert(snap.lifecycle.state == expectedState);
            assert(snap.lifecycle.reason == expectedReason);
            assert(snap.active.baud == 0);
            assert(snap.reservation.use == UartUse::Terminal && snap.reservation.profile.pins.tx == 6);
            assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Tx), matching, 5) == UartReason::NotReady);
        }
    }
    // A different controller provides no evidence about the approved mapping.
    UartPolicy policy(uart1);
    open(policy, terminal, uart1, 9600);
    for (const auto &other : {stopped(uart0), running(uart2, changedProfile, 9600), UartObservation{}}) {
        assert(policy.requestStart(terminal, other, 4) == Outcome::Rejected);
        assert(policy.snapshot().lifecycle.reason == UartReason::InvalidEndpoint);
        assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Tx), other, 5) == UartReason::InvalidEndpoint);
        assert(policy.state() == UartState::Ready);
        assert(policy.snapshot().active.baud == 9600);
    }
    assert(policy.borrow(request(SerialRole::At, UartUse::Terminal, UartDirection::Tx), matching, 6) == UartReason::Allowed);

    UartPolicy empty(uart1);
    open(empty, unclaimed, uart1, 9600);
    assert(empty.borrow(request(SerialRole::At, UartUse::Conflict, UartDirection::Tx), stopped(uart1), 4) == UartReason::DriverLost);
    assert(empty.state() == UartState::Failed);
    assert(empty.snapshot().reservation.use == UartUse::None);
}

void pppAndPinClaims()
{
    constexpr UartReservation ppp{UartUse::External, {{5, 6, 7}, 115200}};
    UartPolicy bridge(uart2);
    UartPolicy serial(uart1);
    assert(bridge.reserve(ppp, 1) == Outcome::Changed);
    assert(bridge.requestStart(terminal, stopped(uart2), 2) == Outcome::Rejected);
    assert(bridge.requestStart(ppp, stopped(uart2), 3) == Outcome::Changed);
    assert(bridge.finishStart(false, stopped(uart2), 4) == Outcome::Changed);
    assert(bridge.snapshot().reservation.use == UartUse::External);
    assert(bridge.reserve(terminal, 5) == Outcome::Rejected);
    assert(bridge.requestStart(ppp, stopped(uart2), 6) == Outcome::Changed);
    const auto observed = running(uart2, ppp.profile, 115201);
    assert(bridge.finishStart(true, observed, 7) == Outcome::Changed);
    assert(bridge.borrow(request(SerialRole::External, UartUse::External, UartDirection::RxTx, ppp.profile, uart2), observed, 8) == UartReason::RoleConflict);
    assert(bridge.borrow(request(SerialRole::Tnc, UartUse::Terminal, UartDirection::RxTx, ppp.profile, uart2), observed, 9) == UartReason::RoleConflict);
    assert(bridge.requestStart(ppp, stopped(uart2), 10) == Outcome::Changed);
    assert(bridge.state() == UartState::Starting);
    // A failed modem start can leave its DTE installed even without a SIM.
    assert(bridge.finishStart(false, observed, 11) == Outcome::Changed);
    assert(bridge.state() == UartState::Unverified);
    assert(bridge.requestStart(ppp, observed, 12) == Outcome::Rejected);
    assert(bridge.requestStart(ppp, stopped(uart2), 13) == Outcome::Changed);
    assert(bridge.finishStart(false, stopped(uart2), 14) == Outcome::Changed);
    // A boot or transaction coordinator checks these before reserving new pins.
    const auto claimed = bridge.snapshot().reservation.profile.pins;
    assert(pinsOverlap(claimed, terminal.profile.pins));
    assert(pinsOverlap(claimed, {-1, -1, 7}));
    assert(pinOverlaps(5, claimed));
    assert(pinOverlaps(6, claimed));
    assert(pinOverlaps(7, claimed));
    assert(!pinOverlaps(-1, claimed));
    assert(!pinsOverlap(claimed, {-1, -1, -1}));
    assert(!pinsOverlap(claimed, {8, 9, 10}));
    assert(serial.state() == UartState::Closed);
    assert(validProfile({UartUse::External, {{5, 6, -1}, 115200}}));
    assert(!validProfile({UartUse::External, {{5, -1, 7}, 115200}}));
    assert(!validProfile({UartUse::External, {{5, 6, 5}, 115200}}));
    assert(!validProfile({UartUse::Terminal, {{5, 6, 7}, 115200}}));
    assert(!validProfile({UartUse::Modbus, {{5, -1, -1}, 9600}}));
    assert(!validProfile({UartUse::Terminal, {{-1, -1, -1}, 9600}}));
    assert(!validProfile({UartUse::Terminal, {{-2, 6, -1}, 9600}}));
    assert(!validProfile({static_cast<UartUse>(255), serialProfile}));
    assert(!validPins({5, 5, -1}));
    assert(!validPins({5, 6, -2}));
    assert(validPins({-1, -1, -1}));
    assert(validPins({-1, -1, 7}));
}

void modbusAndDe()
{
    constexpr UartProfile modbusProfile{{8, 9, -1}, 19200};
    constexpr UartReservation modbus{UartUse::Modbus, modbusProfile};
    const auto observed = running(uart1, modbusProfile, modbusProfile.baud);
    UartPolicy policy(uart1);
    open(policy, modbus, uart1, observed.baud);
    assert(policy.borrow(request(SerialRole::Modbus, UartUse::Modbus, UartDirection::RxTx, modbusProfile), observed, 4) == UartReason::Allowed);
    // DE is chosen for each transaction. It must be checked against every
    // reservation, including the local profile and PPP reset pin.
    constexpr UartPins pppPins{5, 6, 7};
    const auto pins = policy.snapshot().reservation.profile.pins;
    assert(!pinOverlaps(10, pins) && !pinOverlaps(10, pppPins));
    assert(!pinOverlaps(11, pins) && !pinOverlaps(11, pppPins));
    assert(pinOverlaps(8, pins));
    assert(pinOverlaps(7, pppPins));
    assert(!pinOverlaps(-1, pins) && !pinOverlaps(-1, pppPins));
    assert(policy.borrow(request(SerialRole::Modbus, UartUse::Conflict, UartDirection::RxTx, modbusProfile), observed, 5) == UartReason::Allowed);
    assert(policy.snapshot().active.pins.aux == -1);
}

} // namespace

int main()
{
    routes();
    sharedTerminal();
    bootConflictAndFirstClaim();
    directions();
    invalidRequestsStillObserveOwner();
    failuresAndIdentity();
    pppAndPinClaims();
    modbusAndDe();
    std::printf("UART policy cases passed (instance size %zu bytes)\n", sizeof(UartPolicy));
}
