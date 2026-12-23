#include "bus/uart.h"
#include "board/profile.h"
#include "bus/serial_target.h"
#include "uart_policy.h"

#include <driver/gpio.h>
#include <driver/uart.h>
#include <esp32-hal-periman.h>
#include <esp32-hal-uart.h>
#include <freertos/FreeRTOS.h>
#include <cstring>

namespace fw::bus {
namespace {

struct Owner {
    HardwareSerial *serial;
    UartPolicy policy;
    unsigned observations = 0;
    bool preparing = false;
    // A stream may still be in use after its readiness has been withdrawn.
    bool borrowed = false;
};

Owner owners[] = {
    {&Serial0, UartPolicy(SerialEndpoint::Uart0)},
    {&Serial1, UartPolicy(SerialEndpoint::Uart1)},
#if SOC_UART_HP_NUM > 2 || (SOC_UART_NUM > 2 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6))
    {&Serial2, UartPolicy(SerialEndpoint::Uart2)},
#endif
};

constexpr int controllerCount = sizeof(owners) / sizeof(owners[0]);
portMUX_TYPE ownerMux = portMUX_INITIALIZER_UNLOCKED;
uint64_t fixedPins = 0;
uint64_t excludedPins = 0; // Guarded by ownerMux.
// Immutable once setup publishes the UART reservations.
bool atTaskAtBoot = false;
bool uart0TransferAllowed = false;
// The GNSS of a handheld is on the pins that the core has given to UART0.
constexpr bool uart1OnUart0Pins = fw::board::profile.uart1.rx == SOC_RX0 && fw::board::profile.uart1.tx == SOC_TX0;
bool modbusBusy = false;
int8_t modbusDe = -1;

constexpr char prepareTag[] = "FW_UART_PREPARE";
constexpr char deTag[] = "FW_MODBUS_DE";

struct Guard {
    Guard() { portENTER_CRITICAL(&ownerMux); }
    ~Guard() { portEXIT_CRITICAL(&ownerMux); }
};

int controllerOf(SerialEndpoint endpoint)
{
    switch (endpoint) {
    case SerialEndpoint::Uart0: return 0;
    case SerialEndpoint::Uart1: return 1;
    case SerialEndpoint::Uart2: return controllerCount > 2 ? 2 : -1;
    default: return -1;
    }
}

SerialEndpoint endpointOf(int controller)
{
    return static_cast<SerialEndpoint>(static_cast<int>(SerialEndpoint::Uart0) + controller);
}

RequestedSerialRoutes routes(const settings::SerialSettings &s)
{
    return {
        resolveSerialRoute(SerialRole::At, atTaskAtBoot ? s.atChannel : 0, kSerialTarget),
        resolveSerialRoute(SerialRole::Tnc, s.tncEnabled && s.tncMode >= 1 && s.tncMode <= 3 ? s.tncChannel : 0, kSerialTarget),
        resolveSerialRoute(SerialRole::Gnss, s.gnssChannel, kSerialTarget),
        resolveSerialRoute(SerialRole::Modbus, s.modbusChannel, kSerialTarget),
        resolveSerialRoute(SerialRole::External, s.externalUart, kSerialTarget)
    };
}

SerialEndpoint routeFor(const RequestedSerialRoutes &r, SerialRole role)
{
    switch (role) {
    case SerialRole::At: return r.at;
    case SerialRole::Tnc: return r.tnc;
    case SerialRole::Gnss: return r.gnss;
    case SerialRole::Modbus: return r.modbus;
    case SerialRole::External: return r.external;
    }
    return SerialEndpoint::Unsupported;
}

UartProfile profileOf(const settings::UartSettings &s)
{
    return {{s.rx, s.tx, -1}, s.baud};
}

UartProfile profileOf(ExternalUart w)
{
    return {{w.rx, w.tx, w.aux}, w.baud};
}

bool sameProfile(UartProfile a, UartProfile b)
{
    return a.pins.rx == b.pins.rx && a.pins.tx == b.pins.tx &&
           a.pins.aux == b.pins.aux && a.baud == b.baud;
}

uint64_t pinMask(int pin)
{
    return pin >= 0 && pin < 64 ? uint64_t{1} << pin : 0;
}

uint64_t pinMask(UartPins pins)
{
    return pinMask(pins.rx) | pinMask(pins.tx) | pinMask(pins.aux);
}

bool validPin(int pin, bool output)
{
    return pin == -1 || (pin >= 0 && pin < 64 && pin < SOC_GPIO_PIN_COUNT &&
        GPIO_IS_VALID_GPIO(pin) && (!output || GPIO_IS_VALID_OUTPUT_GPIO(pin)));
}

bool validPinMask(uint64_t pins)
{
    if (pins == 0)
        return false;
    for (int pin = 0; pins; ++pin, pins >>= 1) {
        if ((pins & 1) && !validPin(pin, false))
            return false;
    }
    return true;
}

bool boardUseAllowed(UartUse use, UartPins pins)
{
    if constexpr (fw::board::profile.gnssSoldered)
    {
        // The module drives the RX pin of uart1 and listens on the TX pin. An unused ready
        // port can later become the one of the GNSS, but no other protocol gets the pins.
        constexpr const fw::board::Uart &gnss = fw::board::profile.uart1;
        if (pins.rx == gnss.tx || pins.tx == gnss.rx || pins.aux == gnss.rx || pins.aux == gnss.tx)
            return false;
        if (pins.rx == gnss.rx || pins.tx == gnss.tx)
            return use == UartUse::None || use == UartUse::Gnss;
    }
    return true;
}

bool validWiring(int controller, const UartReservation &request)
{
    const auto &p = request.profile.pins;
    if (!validProfile(request) || !validPin(p.rx, false) ||
        !validPin(p.tx, true) || !validPin(p.aux, true) ||
        request.profile.baud > UART_BITRATE_MAX)
        return false;
    if (!boardUseAllowed(request.use, p))
        return false;
    if (request.use == UartUse::External && request.profile.baud == 0)
        return false;
#if defined(SOC_UART_LP_NUM) && SOC_UART_LP_NUM > 0 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6)
    if (controller >= SOC_UART_HP_NUM &&
        ((p.rx != -1 && p.rx != LP_RX0) || (p.tx != -1 && p.tx != LP_TX0)))
        return false;
#else
    (void)controller;
#endif
    return true;
}

bool fixedOverlap(UartPins p)
{
    return fixedPins & pinMask(p);
}

// Disabled UARTs with a terminal or Modbus setting cannot start on demand. An external
// driver has its own wiring, so the settings of its UART claim nothing.
bool requestedController(const settings::SerialSettings &s, int controller, UartUse use)
{
    return s.externalUart != controller &&
           (s.uart[controller].enabled || (controller > 0 && use == UartUse::Gnss));
}

// Called under the metadata lock. Only actual claims are considered here.
bool claimedOverlap(int controller, uint64_t pins)
{
    if (pins & (excludedPins | pinMask(modbusDe)))
        return true;
    for (int i = 0; i < controllerCount; ++i) {
        if (i != controller && owners[i].policy.state() != UartState::Closed &&
            (pins & pinMask(owners[i].policy.snapshot().reservation.profile.pins)))
            return true;
    }
    return false;
}

// Established reservations include failed starts and take precedence over
// live requests to change their profile. For new on-demand starts and DE
// claims, also consider requests for still unclaimed controllers.
bool overlapsOther(int controller, UartPins pins, const settings::SerialSettings *current = nullptr)
{
    if (fixedOverlap(pins) || claimedOverlap(controller, pinMask(pins)))
        return true;
    if (!current)
        return false;
    const auto selected = routes(*current);
    for (int i = 0; i < controllerCount; ++i) {
        if (i != controller && owners[i].policy.state() == UartState::Closed &&
            requestedController(*current, i, requestedUse(endpointOf(i), selected)) &&
            pinsOverlap(pins, profileOf(current->uart[i]).pins))
            return true;
    }
    return false;
}

bool installed(int controller)
{
    return uart_is_driver_installed(static_cast<uart_port_t>(controller));
}

bool ownedPin(int pin, peripheral_bus_type_t type, int controller)
{
    return pin == -1 || (perimanGetPinBusType(pin) == type &&
                         perimanGetPinBusNum(pin) == controller);
}

bool preboundUart0Pair()
{
    return !installed(0) &&
           uart_get_RxPin(0) == SOC_RX0 && uart_get_TxPin(0) == SOC_TX0 &&
           ownedPin(SOC_RX0, ESP32_BUS_TYPE_UART_RX, 0) &&
           ownedPin(SOC_TX0, ESP32_BUS_TYPE_UART_TX, 0);
}

bool taggedGpio(int pin, const char *tag)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_GPIO &&
           perimanGetPinBusExtraType(pin) == tag;
}

bool availablePin(int pin, peripheral_bus_type_t type, int controller, bool transfer)
{
    if (pin == -1)
        return true;
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_INIT ||
           ownedPin(pin, type, controller) || taggedGpio(pin, prepareTag) ||
           (transfer && ownedPin(pin, type, 0));
}

bool consoleSafe(int controller, UartUse use, UartPins pins)
{
    if (use == UartUse::Terminal || use == UartUse::None || pins.tx == -1)
        return true;
    return uartGetDebug() != controller && (controller != 0 || kSerialTarget.usbCdcOnBoot);
}

bool stoppedAndAdmitted(int controller, const UartReservation &r, bool boot)
{
    if (installed(controller) || !consoleSafe(controller, r.use, r.profile.pins))
        return false;
    const auto p = r.profile.pins;
    const int oldRx = uart_get_RxPin(controller);
    const int oldTx = uart_get_TxPin(controller);
    // A negative argument to HardwareSerial::begin retains a previous pin.
    if ((p.rx == -1 && oldRx != -1) || (p.tx == -1 && oldTx != -1) ||
        !ownedPin(oldRx, ESP32_BUS_TYPE_UART_RX, controller) ||
        !ownedPin(oldTx, ESP32_BUS_TYPE_UART_TX, controller))
        return false;
    bool transfer = false;
    // The HT uses the core's prebound UART0 pads on UART1. Peripheral
    // Manager detaches UART0's signals when pinMode claims the pair. Setup
    // approves the exact reservation; only a boot-reserved GNSS profile can
    // use that approval for a later explicit start. Recheck the actual pads.
    if (uart1OnUart0Pins && uart0TransferAllowed && controller == 1 &&
        (boot || r.use == UartUse::Gnss) &&
        p.rx == SOC_RX0 && p.tx == SOC_TX0 && preboundUart0Pair())
        transfer = true;
    return availablePin(p.rx, ESP32_BUS_TYPE_UART_RX, controller, transfer) &&
           availablePin(p.tx, ESP32_BUS_TYPE_UART_TX, controller, transfer);
}

UartObservation observe(int controller, const UartReservation &approved, bool boot = false)
{
    UartObservation result{endpointOf(controller), UartHardwareState::Unknown, {}, 0};
    if (!installed(controller)) {
        if (stoppedAndAdmitted(controller, approved, boot))
            result.state = UartHardwareState::Stopped;
        return result;
    }
    const auto p = approved.profile.pins;
    if (!static_cast<bool>(*owners[controller].serial) ||
        uart_get_RxPin(controller) != p.rx || uart_get_TxPin(controller) != p.tx ||
        !ownedPin(p.rx, ESP32_BUS_TYPE_UART_RX, controller) ||
        !ownedPin(p.tx, ESP32_BUS_TYPE_UART_TX, controller))
        return result;
    // Read the same IDF baud value used by HardwareSerial::baudRate without
    // waiting on the Arduino UART mutex held by a concurrent terminal writer.
    uint32_t baud = 0;
    if (uart_get_baudrate(static_cast<uart_port_t>(controller), &baud) != ESP_OK || baud == 0)
        return result;
    result.state = UartHardwareState::Running;
    result.pins = p;
    result.baud = baud;
    return result;
}

SerialStatus statusOf(UartReason reason)
{
    switch (reason) {
    case UartReason::Allowed:
    case UartReason::AlreadyReady:
    case UartReason::BeginSucceeded: return SerialStatus::Ready;
    case UartReason::RoleConflict: return SerialStatus::Conflict;
    case UartReason::ProfileMismatch: return SerialStatus::PendingReboot;
    case UartReason::InvalidEndpoint: return SerialStatus::Unsupported;
    case UartReason::InvalidProfile: return SerialStatus::InvalidProfile;
    case UartReason::DirectionUnavailable: return SerialStatus::DirectionUnavailable;
    default: return SerialStatus::NotReady;
    }
}

bool preparePin(int pin, int mode)
{
    if (pin == -1)
        return true;
    pinMode(pin, mode);
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_GPIO &&
           perimanSetPinBusExtraType(pin, prepareTag);
}

// No metadata lock around the HAL. The preparation flag covers observation
// before RequestStart, the hardware call, and FinishStart.
SerialStatus start(int controller, UartReservation request, bool boot,
                   const settings::SerialSettings *current = nullptr)
{
    auto &owner = owners[controller];
    const uint32_t now = millis();
    {
        Guard lock;
        if (owner.preparing || owner.observations)
            return SerialStatus::NotReady;
        const auto snapshot = owner.policy.snapshot();
        if (snapshot.lifecycle.state == UartState::Closed) {
            if (!validWiring(controller, request))
                return SerialStatus::InvalidProfile;
            if (overlapsOther(controller, request.profile.pins, current))
                return SerialStatus::Conflict;
            owner.policy.reserve(request, now);
        } else {
            if (snapshot.reservation.use != request.use &&
                snapshot.reservation.use != UartUse::None)
                return SerialStatus::Conflict;
            if (!sameProfile(snapshot.reservation.profile, request.profile))
                return SerialStatus::PendingReboot;
            request = snapshot.reservation;
        }
        // A non-owning Stream handle may outlive a failed observation.
        if (owner.borrowed)
            return SerialStatus::NotReady;
        owner.preparing = true;
    }
    const auto observed = observe(controller, request, boot);
    {
        Guard lock;
        const auto outcome = owner.policy.requestStart(request, observed, now);
        if (outcome != fsm::Outcome::Changed || owner.policy.state() != UartState::Starting) {
            const auto status = statusOf(owner.policy.snapshot().lifecycle.reason);
            owner.preparing = false;
            return status;
        }
    }

    const auto p = request.profile.pins;
    const bool rxReady = preparePin(p.rx,
        p.rx >= 0 && GPIO_IS_VALID_OUTPUT_GPIO(p.rx) ? INPUT_PULLUP : INPUT);
    const bool txReady = rxReady && preparePin(p.tx, OUTPUT);
    if (txReady) {
        const uint32_t baud = !boot && request.profile.baud == 0 ? 9600 : request.profile.baud;
        owner.serial->begin(baud, SERIAL_8N1, p.rx, p.tx);
    }
    const auto result = observe(controller, request, boot);
    const auto finishedAt = millis();
    Guard lock;
    owner.policy.finishStart(txReady, result, finishedAt);
    owner.preparing = false;
    return statusOf(owner.policy.snapshot().lifecycle.reason);
}

SerialPort borrowHardware(int controller, SerialRole role, UartUse selectedUse,
                          UartDirection direction, const UartProfile *requestProfile,
                          bool terminalOnly = false)
{
    const auto endpoint = endpointOf(controller);
    auto &owner = owners[controller];
    const uint32_t now = millis();
    UartReservation approved;
    {
        Guard lock;
        if (owner.preparing)
            return {nullptr, endpoint, SerialStatus::NotReady};
        const auto snapshot = owner.policy.snapshot();
        approved = snapshot.reservation;
        if (snapshot.lifecycle.state != UartState::Ready) {
            const bool conflict = approved.use == UartUse::External ||
                selectedUse == UartUse::External || selectedUse == UartUse::Conflict;
            return {nullptr, endpoint, conflict ? SerialStatus::Conflict : SerialStatus::NotReady};
        }
        if (terminalOnly && approved.use != UartUse::Terminal)
            return {nullptr, endpoint, SerialStatus::Conflict};
        ++owner.observations;
    }
    const auto observed = observe(controller, approved);
    // Keep the console restriction even when an unclaimed ready port acquires
    // its first client or the debug routing changes after initialization.
    const UartUse use = approved.use == UartUse::None ? selectedUse : approved.use;
    const bool safe = boardUseAllowed(use, approved.profile.pins) &&
                      consoleSafe(controller, use, approved.profile.pins);
    Guard lock;
    --owner.observations;
    const auto reason = owner.policy.borrow(
        {role, endpoint, safe ? selectedUse : UartUse::Conflict,
         requestProfile ? *requestProfile : approved.profile, direction},
        observed, now);
    if (reason != UartReason::Allowed)
        return {nullptr, endpoint, statusOf(reason)};
    if (!safe)
        return {nullptr, endpoint, SerialStatus::Conflict};
    owner.borrowed = true;
    return {owner.serial, endpoint, SerialStatus::Ready, observed.baud};
}

SerialPort borrow(const settings::SerialSettings &s, const RequestedSerialRoutes &selected,
                  SerialRole role, UartDirection direction, bool allowDisabled = false)
{
    const auto endpoint = routeFor(selected, role);
    if (endpoint == SerialEndpoint::Disabled)
        return {nullptr, endpoint, SerialStatus::Disabled};
    if (endpoint == SerialEndpoint::UsbCdc) {
        if (direction != UartDirection::Rx && direction != UartDirection::Tx &&
            direction != UartDirection::RxTx)
            return {nullptr, endpoint, SerialStatus::DirectionUnavailable};
        return {&Serial, endpoint, SerialStatus::Ready};
    }
    const int controller = controllerOf(endpoint);
    if (controller < 0)
        return {nullptr, endpoint, SerialStatus::Unsupported};
    if (!s.uart[controller].enabled && !allowDisabled)
        return {nullptr, endpoint, SerialStatus::Disabled};
    const auto profile = profileOf(s.uart[controller]);
    return borrowHardware(controller, role, requestedUse(endpoint, selected),
                          direction, &profile);
}

// Unused, or bound to the external driver as the given type.
bool externalPin(int pin, int type, const void *driver)
{
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_INIT ||
           perimanGetPinBus(pin, static_cast<peripheral_bus_type_t>(type)) == driver;
}

bool externalPinsAdmitted(int controller, const ExternalUart &external, bool requireStopped)
{
    const UartPins pins = profileOf(external).pins;
    const auto bound = [](int pin, int type) {
        return perimanGetPinBus(pin, static_cast<peripheral_bus_type_t>(type));
    };
    const bool stopped = !installed(controller);
    // Core setup can prebind UART0 before any driver is installed.
    const bool prebound = stopped && controller == 0 &&
        pins.rx == SOC_RX0 && pins.tx == SOC_TX0 &&
        uart_get_RxPin(0) == pins.rx && uart_get_TxPin(0) == pins.tx &&
        ownedPin(pins.rx, ESP32_BUS_TYPE_UART_RX, 0) &&
        ownedPin(pins.tx, ESP32_BUS_TYPE_UART_TX, 0);
    if (!external.driver || !consoleSafe(controller, UartUse::External, pins) ||
        (!prebound && (!externalPin(pins.rx, external.rxType, external.driver) ||
                       !externalPin(pins.tx, external.txType, external.driver))))
        return false;
    if (!stopped && (requireStopped ||
        bound(pins.rx, external.rxType) != external.driver ||
        bound(pins.tx, external.txType) != external.driver))
        return false;
    if (pins.aux == -1 || perimanGetPinBusType(pins.aux) == ESP32_BUS_TYPE_INIT)
        return true;
    const char *tag = perimanGetPinBusExtraType(pins.aux);
    return perimanGetPinBusType(pins.aux) == ESP32_BUS_TYPE_GPIO && tag && external.auxTag &&
           std::strcmp(tag, external.auxTag) == 0;
}

// Serialize the single ModbusMaster and reserve its transient DE pin together.
bool reserveDe(const settings::SerialSettings &s, int pin)
{
    if (!validPin(pin, true) || pin == SOC_RX0 || pin == SOC_TX0)
        return false;
    const UartPins de{-1, -1, static_cast<int8_t>(pin)};
    if (!boardUseAllowed(UartUse::Modbus, de))
        return false;
    Guard lock;
    if (modbusBusy || (pin != -1 && overlapsOther(-1, de, &s)))
        return false;
    modbusBusy = true;
    modbusDe = pin;
    return true;
}

void releaseDe()
{
    Guard lock;
    modbusDe = -1;
    modbusBusy = false;
}

} // namespace

bool UartPinSet::reserve(uint64_t pins)
{
    const uint64_t added = pins & ~pins_;
    if (!added)
        return pins != 0;
    if (!validPinMask(added))
        return false;
    Guard lock;
    if (claimedOverlap(-1, added))
        return false;
    excludedPins |= added;
    pins_ |= added;
    return true;
}

void UartPinSet::release(uint64_t pins)
{
    const uint64_t removed = pins & pins_;
    if (!removed)
        return;
    Guard lock;
    excludedPins &= ~removed;
    pins_ &= ~removed;
}

UartPinExclusion::UartPinExclusion(uint64_t pins)
{
    pins_.reserve(pins);
}

UartPinExclusion::~UartPinExclusion()
{
    pins_.release(pins_.mask());
}

void reserveExternalUart(int controller, const ExternalUart &external, uint32_t now)
{
    if (controller < 0)
        return;
    const UartReservation r{UartUse::External, profileOf(external)};
    bool reserved = false;
    if (validWiring(controller, r) && !fixedOverlap(r.profile.pins)) {
        UartPinExclusion claim(pinMask(r.profile.pins));
        if (claim && externalPinsAdmitted(controller, external, true)) {
            // Keep the temporary claim until the permanent reservation
            // is published. Admission above runs without ownerMux held.
            Guard lock;
            reserved = owners[controller].policy.reserve(r, now) == fsm::Outcome::Changed;
        }
    }
    if (!reserved) {
        log_e("UART%d: the pins of the external driver are not free", controller);
    }
}

void initializeUarts(const settings::SerialSettings &s, uint64_t reservedPins, ExternalUart external)
{
    fixedPins = reservedPins;
    atTaskAtBoot = s.tncEnabled;
    const auto selected = routes(s);
    if constexpr (kSerialTarget.usbCdcOnBoot)
        Serial.begin(115200);
    const int externalController = controllerOf(selected.external);
    const auto now = millis();
    // Before the other ports, so that none of them takes its pins.
    if (external.reserve)
        external.reserve(externalController, external, now);
    UartReservation requested[controllerCount];
    bool candidate[controllerCount]{};
    for (int i = 0; i < controllerCount; ++i) {
        if (i == externalController)
            continue;
        auto use = requestedUse(endpointOf(i), selected);
        if (i == 0 && s.uart[0].enabled && !kSerialTarget.usbCdcOnBoot && use == UartUse::None)
            use = UartUse::Terminal; // Legacy diagnostic console.
        if (use == UartUse::Conflict) {
            log_e("UART%d role conflict", i);
            use = UartUse::None;
        }
        requested[i] = {use, profileOf(s.uart[i])};
        candidate[i] = requestedController(s, i, use) && validWiring(i, requested[i]);
        if (candidate[i] && !consoleSafe(i, use, requested[i].profile.pins))
            candidate[i] = false;
    }
    bool conflict[controllerCount]{};
    {
        Guard lock;
        // Existing external and board claims take precedence over ordinary UARTs.
        for (int i = 0; i < controllerCount; ++i) {
            if (candidate[i] && overlapsOther(i, requested[i].profile.pins)) {
                candidate[i] = false;
                conflict[i] = true;
            }
        }
        for (int i = 0; i < controllerCount; ++i) {
            if (!candidate[i])
                continue;
            for (int j = i + 1; j < controllerCount; ++j) {
                if (candidate[j] && pinsOverlap(requested[i].profile.pins, requested[j].profile.pins))
                    conflict[i] = conflict[j] = true;
            }
        }
        for (int i = 0; i < controllerCount; ++i) {
            if (candidate[i] && !conflict[i])
                owners[i].policy.reserve(requested[i], now);
        }
        if constexpr (uart1OnUart0Pins)
        {
            // An AT/terminal channel pointing to a disabled UART0 is not a
            // reservation. A real UART0 owner or enabled UART0 blocks transfer.
            const auto uart1 = owners[1].policy.snapshot();
            const auto pins = uart1.reservation.profile.pins;
            uart0TransferAllowed = !s.uart[0].enabled &&
                owners[0].policy.state() == UartState::Closed &&
                uart1.lifecycle.state == UartState::Reserved &&
                pins.rx == SOC_RX0 && pins.tx == SOC_TX0 &&
                (s.externalUart < 0 || !pinsOverlap(pins, profileOf(external).pins));
        }
    }
    // This can only authorize the core's actual prebound pair seen at boot.
    // No HAL calls while holding the metadata lock.
    if (uart1OnUart0Pins && uart0TransferAllowed)
        uart0TransferAllowed = preboundUart0Pair();
    for (int i = 0; i < controllerCount; ++i) {
        if (i == externalController)
            continue;
        if (candidate[i] && !conflict[i] && s.uart[i].enabled) {
            if (start(i, requested[i], true) != SerialStatus::Ready)
                log_e("UART%d start unavailable", i);
        } else if (s.uart[i].enabled || conflict[i]) {
            log_e("UART%d wiring unavailable", i);
        }
    }
}

bool externalUartApproved(int controller, ExternalUart external, bool requireStopped)
{
    if (controller < 0 || controller >= controllerCount)
        return false;
    const auto profile = profileOf(external);
    {
        Guard lock;
        const auto approved = owners[controller].policy.snapshot().reservation;
        if (approved.use != UartUse::External || !sameProfile(approved.profile, profile))
            return false;
    }
    return externalPinsAdmitted(controller, external, requireStopped);
}

SerialPort serialPort(const settings::SerialSettings &s, SerialRole role, UartDirection direction)
{
    if (role == SerialRole::Modbus || role == SerialRole::External)
        return {nullptr, SerialEndpoint::Unsupported, SerialStatus::Unsupported};
    const auto selected = routes(s);
    if (role == SerialRole::Tnc && selected.tnc != SerialEndpoint::Disabled &&
        s.tncMode == 3 && direction != UartDirection::Rx)
        return {nullptr, selected.tnc, SerialStatus::DirectionUnavailable};
    return borrow(s, selected, role, direction);
}

Stream *consoleStream()
{
    if constexpr (kSerialTarget.usbCdcOnBoot)
        return &Serial;
    else
        return borrowHardware(0, SerialRole::At, UartUse::Terminal,
                              UartDirection::Tx, nullptr, true).stream;
}

void initializeTerminalTimeout(const settings::SerialSettings &s)
{
    if (!s.tncEnabled)
        return;
    const int channel = s.tncChannel;
    // Preserve the legacy timeout mapping for taskSerial startup.
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
    if (channel == 1 && kSerialTarget.usbCdcOnBoot) {
        Serial.setTimeout(10);
        return;
    }
    if (channel != 1 && channel != 2)
        return;
#else
    if (channel != 2)
        return;
#endif
    const int controller = channel - 1;
    if (!s.uart[controller].enabled)
        return;
    const auto profile = profileOf(s.uart[controller]);
    if (!boardUseAllowed(UartUse::Terminal, profile.pins))
        return;
    const auto port = borrowHardware(controller, SerialRole::Tnc, UartUse::Terminal,
                                     UartDirection::Rx, &profile, true);
    if (port) {
        port.stream->setTimeout(10);
        return;
    }
    // An inactive TNC mode can later be enabled on an idle ready port.
    // Preserve its startup timeout without claiming a protocol on that port.
    if (requestedUse(endpointOf(controller), routes(s)) != UartUse::None)
        return;
    auto &owner = owners[controller];
    UartReservation approved;
    {
        Guard lock;
        const auto snapshot = owner.policy.snapshot();
        if (owner.preparing || owner.observations ||
            snapshot.lifecycle.state != UartState::Ready ||
            snapshot.reservation.use != UartUse::None ||
            !sameProfile(profile, snapshot.reservation.profile) || profile.pins.rx == -1)
            return;
        approved = snapshot.reservation;
        owner.preparing = true;
    }
    const auto observed = observe(controller, approved);
    const auto now = millis();
    bool verified;
    {
        Guard lock;
        // With no selected role, RoleConflict means the Ready mapping was
        // revalidated and no protocol ownership was transferred.
        const auto reason = owner.policy.borrow(
            {SerialRole::Tnc, endpointOf(controller), UartUse::None, profile, UartDirection::Rx},
            observed, now);
        verified = reason == UartReason::RoleConflict;
    }
    if (verified)
        owner.serial->setTimeout(10);
    Guard lock;
    owner.preparing = false;
}

SerialPort prepareGnssUart(const settings::SerialSettings &s)
{
    const auto selected = routes(s);
    const int controller = controllerOf(selected.gnss);
    // UART0 retains its explicit setup-only enable requirement.
    const auto first = borrow(s, selected, SerialRole::Gnss, UartDirection::Rx, controller > 0);
    if (first.status != SerialStatus::NotReady || controller <= 0)
        return first;
    if (requestedUse(selected.gnss, selected) != UartUse::Gnss)
        return {nullptr, selected.gnss, SerialStatus::Conflict};
    const auto p = profileOf(s.uart[controller]);
    if (p.pins.rx < 0)
        return {nullptr, selected.gnss, SerialStatus::DirectionUnavailable};
    const auto result = start(controller, {UartUse::Gnss, p}, false, &s);
    if (result != SerialStatus::Ready)
        return {nullptr, selected.gnss, result};
    return borrow(s, selected, SerialRole::Gnss, UartDirection::Rx, true);
}

ModbusLease::ModbusLease(const settings::SerialSettings &s, int de)
{
    if (!reserveDe(s, de))
        return;
    if (de >= 0 && perimanGetPinBusType(de) != ESP32_BUS_TYPE_INIT) {
        releaseDe();
        return;
    }
    const auto port = borrow(s, routes(s), SerialRole::Modbus, UartDirection::RxTx);
    if (!port) {
        releaseDe();
        return;
    }
    if (de >= 0) {
        // Load the inactive latch before enabling the output driver.
        if (gpio_set_level(static_cast<gpio_num_t>(de), LOW) != ESP_OK) {
            releaseDe();
            return;
        }
        pinMode(de, OUTPUT);
        if (perimanGetPinBusType(de) != ESP32_BUS_TYPE_GPIO ||
            !perimanSetPinBusExtraType(de, deTag)) {
            releaseDe();
            return;
        }
        digitalWrite(de, LOW);
    }
    stream_ = port.stream;
    de_ = de;
}

ModbusLease::~ModbusLease()
{
    if (!stream_)
        return;
    if (de_ >= 0 && taggedGpio(de_, deTag)) {
        digitalWrite(de_, LOW);
        perimanClearPinBus(de_);
    }
    releaseDe();
}

void ModbusLease::setTransmit(bool active)
{
    if (stream_ && de_ >= 0 && taggedGpio(de_, deTag))
        digitalWrite(de_, active ? HIGH : LOW);
}

} // namespace fw::bus

#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
// The USB console drops the input that does not fit its receive queue, so one burst
// of the host must fit before taskSerial reads. A KISS frame of AX25_MAX_FRAME_LEN
// with every byte escaped is 663 bytes.
static constexpr size_t kUsbRxBytes = 1024;

// A debug build makes the core begin the console before setup(), and the queue cannot
// be resized safely while its interrupt runs, so it is sized here.
extern "C" void initVariant()
{
    // On failure begin() takes the 256 bytes of the core.
    if (!Serial.setRxBufferSize(kUsbRxBytes))
        log_e("No memory for the USB receive queue");
}
#endif
