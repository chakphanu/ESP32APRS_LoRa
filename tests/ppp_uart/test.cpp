#include "config.h"
#include "config_persistence.h"
#include "bus/uart.h"
#include "core/features.h"
#include "../../src/network/ppp_control.h"
#include "PPP.h"
#include "stdlib_noniso.h"
#include "esp32-hal-periman.h"
#include "wireguard_vpn.h"

#include <cassert>
#include <initializer_list>
#include <string>
#include <vector>

extern "C" char *itoa(int value, char *out, int base) { return ltoa(value, out, base); }
extern "C" char *utoa(unsigned int value, char *out, int base) { return ultoa(value, out, base); }

Configuration config;
bool settingsHeld = false;
MockSerial Serial;
PPPClass PPP;

namespace {

using fw::bus::ExternalUart;
constexpr ExternalUart wiring{17, 18, 19, 460800};
ExternalUart reserved = wiring;
constexpr int controller = 1;
constexpr const char *resetTag = "PPP_MODEM_RST";
constexpr const char *sampleApn = "unit.invalid";
constexpr const char *samplePin = "1234";

struct Pin
{
    peripheral_bus_type_t type = ESP32_BUS_TYPE_INIT;
    void *bus = nullptr;
    const char *tag = nullptr;
};

Pin pins[40];
std::vector<std::string> trace;
std::vector<std::string> commands;
uint32_t timeMs = 1000;
int16_t publishedController = controller;
bool linkConnected = true;
bool modemNetifUp = true;
bool stationUp = false;
bool pingGoogleSuccess = true;
bool editDuringPing = false;
bool editOnRead = false;
unsigned pingCount = 0;
unsigned stationRebuilds = 0;
unsigned readAttempts = 0;
bool mutexBusy = false;
bool mutexAvailable = true;
bool rejectEnd = false;
bool rejectStopped = false;
bool expectedResetHigh = true;
bool failResetClaim = false;
bool failResetTag = false;
bool loseResetInBegin = false;
uint32_t resetAssertedAt = 0;
uint32_t resetReleasedAt = 0;
bool failPins = false;
bool losePinAfterClaim = false;
bool conflictingPin = false;
bool failApn = false;
bool failPin = false;
bool failBegin = false;
bool lateEdit = false;
bool noSim = false;
bool requirePin = false;
bool consolePermitted = true;
bool modemRunning = true;
bool attachedToNetwork = true;
bool connectedToNetwork = true;
bool oldApn = true;
bool oldPin = true;
unsigned endCount = 0;
unsigned modeCount = 0;
unsigned resetCount = 0;
unsigned writeCount = 0;
unsigned beginCount = 0;
unsigned baudCount = 0;
bool vpnReleased = false; // The VPN has let go of the modem since the driver was last ended.
bool lossDuringEnd = false; // The events of a teardown can come while the attempt still runs.

void record(const char *step)
{
    assert(!settingsHeld);
    trace.emplace_back(step);
}

void clearOwnPin(int8_t &pin)
{
    if (pin >= 0)
    {
        assert(pins[pin].type != ESP32_BUS_TYPE_UART_RX);
        pins[pin] = {};
        pin = -1;
    }
}

void prepare()
{
    config.ppp_enable = true;
    config.ppp_serial = controller;
    config.ppp_rx_gpio = wiring.rx;
    config.ppp_tx_gpio = wiring.tx;
    config.ppp_rst_gpio = wiring.aux;
    config.ppp_rst_active = true;
    config.ppp_rst_delay = 500;
    config.ppp_serial_baudrate = wiring.baud;
    config.ppp_gnss = true;
    strcpy(config.ppp_apn, sampleApn);
    strcpy(config.ppp_pin, samplePin);
    modemRunning = false;
}

unsigned count(const char *step)
{
    unsigned result = 0;
    for (const auto &s: trace)
        result += s == step;
    return result;
}

using fw::network::PppReason;

// What a page would show of the modem now.
void expectState(const char *phase, const char *reason, int retrySeconds)
{
    const fw::network::ModemState state = fw::network::modemState();
    assert(!strcmp(state.phase, phase) && !strcmp(state.reason, reason) && state.retrySeconds == retrySeconds);
}

void expectNoIo()
{
    assert(endCount == 0);
    assert(beginCount == 0);
    assert(resetCount == 0);
    assert(trace.empty());
}

void expectNotStarted()
{
    assert(beginCount == 0);
    assert(baudCount == 0);
    assert(commands.empty());
}

} // namespace

namespace fw::settings {

Edit::Edit(bool)
{
    assert(!settingsHeld);
    ++readAttempts;
    if (editOnRead)
    {
        config.ppp_serial = 2;
        publishedController = 2;
        editOnRead = false;
    }
    locked_ = mutexAvailable && !mutexBusy;
    settingsHeld = locked_;
}
Edit::~Edit() { unlock(); }
void Edit::unlock()
{
    if (locked_)
    {
        assert(settingsHeld);
        settingsHeld = false;
        locked_ = false;
    }
}
bool editsAvailable() { return mutexAvailable; }
SerialSettings serialSettings()
{
    assert(!settingsHeld);
    SerialSettings settings{};
    settings.externalUart = publishedController;
    return settings;
}

} // namespace fw::settings

// The driver of the modem is ended only after this, and nothing counts the modem as up.
void fw::network::vpnReleaseModem()
{
    assert(!settingsHeld && !modemUp());
    assert(!strcmp(modemState().phase, "stopping"));
    vpnReleased = true;
}

namespace fw::bus {

// Only initializeUarts() takes this step, which is not part of this test.
void reserveExternalUart(int, const ExternalUart &, uint32_t) { assert(false); }

bool externalUartApproved(int uart, ExternalUart candidate, bool requireStopped)
{
    assert(!settingsHeld);
    // The claim names the modem stack as the owner of the pins.
    assert(candidate.driver == &PPP && candidate.rxType == ESP32_BUS_TYPE_PPP_RX &&
           candidate.txType == ESP32_BUS_TYPE_PPP_TX && !strcmp(candidate.auxTag, "PPP_MODEM_RST") &&
           candidate.reserve == reserveExternalUart);
    if (uart != controller || candidate.rx != reserved.rx ||
        candidate.tx != reserved.tx || candidate.aux != reserved.aux ||
        candidate.baud != reserved.baud || rejectEnd ||
        (requireStopped && (rejectStopped || modemRunning)))
        return false;
    for (auto pin : {candidate.rx, candidate.tx})
    {
        const auto &state = pins[pin];
        if (state.type != ESP32_BUS_TYPE_INIT && state.bus != &PPP)
            return false;
    }
    if (candidate.aux >= 0)
    {
        const auto &state = pins[candidate.aux];
        if (state.type != ESP32_BUS_TYPE_INIT &&
            !(state.type == ESP32_BUS_TYPE_GPIO && state.tag &&
              strcmp(state.tag, resetTag) == 0))
            return false;
    }
    return true;
}

Stream *consoleStream()
{
    assert(!settingsHeld);
    return consolePermitted ? &Serial : nullptr;
}

} // namespace fw::bus

unsigned long millis() { return timeMs; }
void delay(unsigned long ms)
{
    record("delay");
    timeMs += ms;
}

void pinMode(int pin, int mode)
{
    record("pinMode");
    assert(pin >= 0 && pin == reserved.aux);
    if (mode != INPUT)
    {
        assert(mode == (expectedResetHigh ? OUTPUT : OUTPUT_OPEN_DRAIN));
        ++resetCount;
    }
    // Arduino keeps the bus and its tag on a GPIO mode change.
    if (!failResetClaim && pins[pin].type != ESP32_BUS_TYPE_GPIO)
        pins[pin] = {ESP32_BUS_TYPE_GPIO, reinterpret_cast<void *>(pin + 1), nullptr};
}

void digitalWrite(int pin, bool level)
{
    assert(pin == reserved.aux);
    assert(pins[pin].bus != &pins);
    if (writeCount % 2 == 0)
        resetAssertedAt = timeMs;
    else
    {
        resetReleasedAt = timeMs;
        assert(resetReleasedAt - resetAssertedAt == 500);
    }
    record(level ? "high" : "low");
    assert(pins[pin].type == ESP32_BUS_TYPE_GPIO && pins[pin].tag &&
           strcmp(pins[pin].tag, resetTag) == 0);
    assert(level == ((writeCount % 2 == 0) == expectedResetHigh));
    ++writeCount;
}

void mockLog(const char *, ...)
{
    assert(!settingsHeld);
}

void *perimanGetPinBus(uint8_t pin, peripheral_bus_type_t type)
{
    return pins[pin].type == type ? pins[pin].bus : nullptr;
}
peripheral_bus_type_t perimanGetPinBusType(uint8_t pin) { return pins[pin].type; }
const char *perimanGetPinBusExtraType(uint8_t pin) { return pins[pin].tag; }
bool perimanSetPinBusExtraType(uint8_t pin, const char *type)
{
    record("tag");
    if (pins[pin].type == ESP32_BUS_TYPE_INIT || failResetTag)
        return false;
    pins[pin].tag = type;
    return true;
}

bool perimanClearPinBus(uint8_t pin)
{
    assert(pins[pin].type != ESP32_BUS_TYPE_UART_RX);
    pins[pin] = {};
    return true;
}

PPPClass::PPPClass()
    : _dce(nullptr), _pin_tx(-1), _pin_rx(-1), _pin_rts(-1),
      _pin_cts(-1), _pin_rst(-1), _pin(nullptr), _apn(nullptr)
{}
PPPClass::~PPPClass() = default;

void PPPClass::end()
{
    // Never without the VPN off the netif first.
    assert(vpnReleased && !fw::network::modemUp());
    assert(!strcmp(fw::network::modemState().phase, "stopping"));
    vpnReleased = false;
    record("end");
    ++endCount;
    modemRunning = false;
    if (lossDuringEnd)
        deferPppRestart(60000);
    clearOwnPin(_pin_tx);
    clearOwnPin(_pin_rx);
#ifdef MOCK_NEW_PPP
    clearOwnPin(_pin_rst);
#endif
    if (lateEdit && endCount == 1)
    {
        config.ppp_enable = false;
        config.ppp_serial = 2;
        config.ppp_tx_gpio = 21;
        config.ppp_rx_gpio = 22;
        config.ppp_rst_gpio = 23;
        config.ppp_rst_active = false;
        config.ppp_rst_delay = 1;
        config.ppp_serial_baudrate = 9600;
        config.ppp_gnss = false;
        strcpy(config.ppp_apn, "edited.invalid");
        strcpy(config.ppp_pin, "4321");
    }
}

bool PPPClass::setApn(const char *apn)
{
    record("apn");
    assert(apn && strcmp(apn, sampleApn) == 0);
    if (failApn)
        return false;
    oldApn = false;
    return true;
}

bool PPPClass::setPin(const char *pin)
{
    record("pin");
    if (pin)
        assert(strcmp(pin, samplePin) == 0);
    else
        assert(config.ppp_pin[0] == 0);
    if (failPin)
        return false;
    oldPin = false;
    return true;
}

#ifdef MOCK_NEW_PPP
void PPPClass::setResetPin(int8_t pin, bool active, uint32_t ms, uint32_t boot)
{
    assert(boot == 100); // The default of the library.
#else
void PPPClass::setResetPin(int8_t pin, bool active, uint32_t ms)
{
#endif
    record("setResetPin");
    // The driver waits long for the modem only when it has the reset pin,
    // and it takes the level which is NOT the asserted one for a low reset.
    // -1 takes a lost pin back from the driver before end().
    assert(pin < 0 || (pin == reserved.aux && ms == 500 && active == !expectedResetHigh));
    _pin_rst = pin;
    _pin_rst_act_low = active;
    _pin_rst_delay = ms;
}

bool PPPClass::setPins(int8_t tx, int8_t rx, int8_t rts, int8_t cts,
                      esp_modem_flow_ctrl_t flow)
{
    record("setPins");
    assert(tx == wiring.tx && rx == wiring.rx && rts == -1 && cts == -1 &&
           flow == ESP_MODEM_FLOW_CONTROL_NONE);
    _pin_tx = tx;
    _pin_rx = rx;
    pins[tx] = {ESP32_BUS_TYPE_PPP_TX, this, nullptr};
    if (failPins)
    {
        if (conflictingPin)
            pins[rx] = {ESP32_BUS_TYPE_UART_RX, &pins, nullptr};
        return false;
    }
    pins[rx] = losePinAfterClaim ? Pin{} : Pin{ESP32_BUS_TYPE_PPP_RX, this, nullptr};
    return true;
}

bool PPPClass::begin(ppp_modem_model_t model, uint8_t uart, int baud)
{
    record("begin");
    ++beginCount;
#ifdef NAWS4
    assert(model == PPP_MODEM_SIM7000);
#else
    assert(model == PPP_MODEM_SIM800);
#endif
    assert(uart == controller && baud == 115200);
    assert(!oldApn && !oldPin);
    assert(pins[_pin_tx].bus == this && pins[_pin_rx].bus == this);
    assert(_pin_rst == reserved.aux);
    if (_pin_rst >= 0)
    {
        // The pulse of the library, with its own copy of the tag.
        static char driverTag[] = "PPP_MODEM_RST";
        pinMode(_pin_rst, _pin_rst_act_low ? OUTPUT_OPEN_DRAIN : OUTPUT);
        perimanSetPinBusExtraType(_pin_rst, driverTag);
        digitalWrite(_pin_rst, !_pin_rst_act_low);
        delay(_pin_rst_delay);
        digitalWrite(_pin_rst, _pin_rst_act_low);
        delay(100);
    }
    if (loseResetInBegin)
        pins[wiring.aux] = {ESP32_BUS_TYPE_UART_RX, &pins, nullptr};
    if (failBegin)
        return false;
    modemRunning = true;
    return true;
}

bool PPPClass::setBaudrate(int baud)
{
    record("baud");
    assert(baud == int(wiring.baud));
    ++baudCount;
    return true;
}

String PPPClass::cmd(const char *cmd, int)
{
    record("cmd");
    commands.emplace_back(cmd);
    if (strcmp(cmd, "AT+CPIN?") == 0)
    {
        if (noSim)
            return "";
        if (requirePin)
            return "SIM PIN";
        return "READY";
    }
    if (strncmp(cmd, "AT+CPIN=", 8) == 0)
    {
        assert(strcmp(cmd + 8, "\"1234\"") == 0);
        requirePin = false;
    }
    return "ok";
}

String PPPClass::moduleName() const { return "module"; }
String PPPClass::IMEI() const { return "sample"; }
String PPPClass::IMSI() const { return "sample"; }
String PPPClass::operatorName() const { return "operator"; }
int PPPClass::RSSI() const { return 20; }
int PPPClass::BER() const { return 0; }
int PPPClass::radioState() const { return 1; }
int PPPClass::networkMode() const { return 0; }
bool PPPClass::attached() const { return attachedToNetwork; }
bool PPPClass::mode(esp_modem_dce_mode_t m)
{
    record("mode");
    assert(m == (connectedToNetwork || modeCount % 2 == 0 ? ESP_MODEM_MODE_DATA : ESP_MODEM_MODE_COMMAND));
    ++modeCount;
    return true;
}
bool NetworkInterface::started() const { return true; }
bool NetworkInterface::connected() const { return linkConnected; }
bool NetworkInterface::linkUp() const { return modemNetifUp; }
bool NetworkInterface::waitStatusBits(unsigned, unsigned) const { return connectedToNetwork; }

namespace {

bool ping_start(IPAddress ip, int, int, int, int)
{
    ++pingCount;
    if (editDuringPing)
    {
        config.ppp_serial = 2;
        publishedController = 2;
        editDuringPing = false;
    }
    assert(ip.google); // The own address of the modem proves nothing.
    return pingGoogleSuccess;
}
void wifiConnection() { ++stationRebuilds; }
fw::network::HealthCheck health;
// What sampleLinks() of wifi.cpp reads of the station.
uint8_t wifiModeEffective() { return WIFI_STA_FIX; }
struct
{
    struct { bool connected() const { return stationUp; } } STA;
    bool isConnected() const { return stationUp; }
} WiFi;
#include "caller.inc"

// Silent often enough that the modem counts as dead.
void callerSilent()
{
    for (unsigned i = 0; i < fw::network::HealthCheck::silentLimit; ++i)
        callerPing();
}

void testCaller(const std::string &scenario)
{
    if (scenario == "caller_disabled_no_probe")
    {
        config.ppp_enable = false;
        publishedController = -1;
        pingGoogleSuccess = false;
        callerStart();
        callerPing();
        assert(pingCount == 0 && endCount == 0);
        return;
    }
    if (scenario == "caller_wrap" || scenario == "caller_start_busy")
    {
        mutexBusy = true;
        if (scenario == "caller_wrap")
        {
            timeMs = UINT32_MAX - 1000;
            linkConnected = false;
        }
        callerStart();
        assert(readAttempts == 1 && endCount == 0);
        for (unsigned i = 0; i < 2999; ++i)
        {
            timeMs += 10;
            callerService();
        }
        assert(readAttempts == 1 && endCount == 0);
        mutexBusy = false;
        timeMs += 10;
        callerService();
        assert(readAttempts == 2 && endCount == 1);
        return;
    }

    if (scenario == "caller_loss_during_start")
    {
        // The attempt answers it: the next one comes a minute after its end.
        lossDuringEnd = true;
        callerStart();
        const uint32_t ended = timeMs;
        linkConnected = false;
        timeMs = ended + 59999;
        callerService();
        assert(readAttempts == 1);
        ++timeMs;
        callerService();
        assert(readAttempts == 2 && endCount == 2);
        return;
    }

    if (scenario == "caller_station_up")
    {
        stationUp = true;
        pingGoogleSuccess = false;
        callerStart();
        timeMs += 31000;
        callerPing();
        assert(pingCount == 0 && endCount == 1); // The answer would come by the station.
        stationUp = false;
        const uint32_t restarted = timeMs;
        callerPing();
        callerPing();
        assert(pingCount == 2 && endCount == 1); // Not for two lost pings.
        callerPing();
        assert(pingCount == 3 && endCount == 2);
        timeMs = restarted + 59999; // The start itself takes a while.
        callerSilent();
        assert(endCount == 2); // Not again within a minute.
        ++timeMs;
        callerPing();
        assert(endCount == 3);
        return;
    }

    if (scenario == "caller_zero_cooldown")
        timeMs = 0;
    else if (scenario == "caller_normal_wrap" || scenario == "caller_normal_event")
        timeMs = UINT32_MAX - 10000;

    callerStart();
    assert(endCount == 1 && beginCount == 1);
    if (scenario == "caller_zero_cooldown")
    {
        pingGoogleSuccess = false;
        callerSilent();
        assert(endCount == 1);
        return;
    }
    if (scenario == "caller_delayed_enable" || scenario == "caller_long_connected")
    {
        const bool disabled = scenario == "caller_delayed_enable";
        if (disabled)
        {
            config.ppp_enable = false;
            publishedController = -1;
            linkConnected = false;
        }
        timeMs += 25u * 24u * 60u * 60u * 1000u;
        callerService();
        assert(readAttempts == 1 && endCount == 1);
        config.ppp_enable = true;
        publishedController = controller;
        linkConnected = false;
        callerService();
        assert(readAttempts == 2 && endCount == 2);
        return;
    }
    if (scenario == "caller_normal_wrap" || scenario == "caller_normal_event")
    {
        linkConnected = false;
        const bool event = scenario == "caller_normal_event";
        if (event)
            callerLostIp();
        callerService();
        assert(readAttempts == 1);
        timeMs += 59999;
        callerService();
        assert(readAttempts == 1);
        ++timeMs;
        callerService();
        assert(readAttempts == 2 && endCount == 2);
        return;
    }
    if (scenario == "caller_route_during_ping")
    {
        timeMs += 31000;
        pingGoogleSuccess = false;
        callerPing();
        callerPing();
        editDuringPing = true;
        callerPing();
        assert(readAttempts == 2 && endCount == 1);
        return;
    }

    if (scenario == "caller_disconnected_busy")
    {
        linkConnected = false;
        timeMs += 600001;
        mutexBusy = true;
        callerService();
    }
    else
    {
        timeMs += 31000;
        if (scenario == "caller_connected_busy")
            modemNetifUp = false; // The session still stands, its netif does not.
        else
            pingGoogleSuccess = false;
        mutexBusy = true;
        scenario == "caller_connected_busy" ? callerPing() : callerSilent();
    }
    assert(readAttempts == 2 && endCount == 1);

    if (scenario == "caller_cancel_disable" || scenario == "caller_cancel_route")
    {
        if (scenario == "caller_cancel_disable")
        {
            config.ppp_enable = false;
            publishedController = -1;
        }
        else
        {
            config.ppp_serial = 2;
            publishedController = 2;
        }
        callerService();
        config.ppp_enable = true;
        config.ppp_serial = controller;
        publishedController = controller;
        mutexBusy = false;
        timeMs += 31000;
        callerService();
        assert(readAttempts == 2 && endCount == 1);
        return;
    }

    if (scenario == "caller_event")
        callerLostIp();

    // Repeated ping failure before the pending retry is due cannot reenter.
    if (linkConnected)
        callerPing();
    timeMs += 29999;
    callerService();
    assert(readAttempts == 2 && endCount == 1);

    if (scenario == "caller_route_during_retry")
    {
        mutexBusy = false;
        editOnRead = true;
        ++timeMs;
        callerService();
        assert(readAttempts == 3 && endCount == 1);
        return;
    }

    // Still busy at the due time: defer a full new window.
    ++timeMs;
    callerService();
    assert(readAttempts == 3 && endCount == 1);
    mutexBusy = false;
    timeMs += 29999;
    callerService();
    assert(readAttempts == 3 && endCount == 1);
    ++timeMs;
    callerService();
    assert(readAttempts == 4 && endCount == 2 && beginCount == 2);

    linkConnected = false;
    timeMs += 59999;
    callerService();
    assert(readAttempts == 4);
    ++timeMs;
    callerService();
    assert(readAttempts == 5 && endCount == 3);
}

} // namespace

int main(int argc, char **argv)
{
    assert(argc == 2);
    prepare();
    std::string scenario(argv[1]);
    if (scenario.rfind("caller_", 0) == 0)
    {
        testCaller(scenario);
        assert(stationRebuilds == 0); // No probe of an Internet address rebuilds the station.
        return 0;
    }
    if (scenario == "success_low" || scenario == "begin_fail_low")
        expectedResetHigh = config.ppp_rst_active = false;
    if (scenario == "busy")
        mutexBusy = true;
    else if (scenario == "disabled")
        config.ppp_enable = false;
    else if (scenario == "invalid")
        config.ppp_serial = 255;
    else if (scenario == "apn_terminator")
        memset(config.ppp_apn, 'a', sizeof(config.ppp_apn));
    else if (scenario == "pin_terminator")
        memset(config.ppp_pin, '1', sizeof(config.ppp_pin));
    else if (scenario == "invalid_pin")
        config.ppp_pin[0] = 'x';
    else if (scenario == "bad_profile")
        config.ppp_serial_baudrate = 1;
    else if (scenario == "pre_end")
        rejectEnd = true;
    else if (scenario == "post_end")
        rejectStopped = true;
    else if (scenario == "no_reset")
        reserved.aux = config.ppp_rst_gpio = -1;
    else if (scenario == "reset_claim")
        failResetClaim = true;
    else if (scenario == "reset_tag")
        failResetTag = true;
    else if (scenario == "reset_lost_begin")
        loseResetInBegin = true;
    else if (scenario == "setpins_fail" || scenario == "retry_after_fail")
        failPins = true;
    else if (scenario == "lost_claim")
        losePinAfterClaim = true;
    else if (scenario == "setpins_conflict")
        failPins = conflictingPin = true;
    else if (scenario == "apn_fail")
        failApn = true;
    else if (scenario == "pin_fail")
        failPin = true;
    else if (scenario == "begin_fail" || scenario == "begin_fail_low")
        failBegin = true;
    else if (scenario == "late_edit")
        lateEdit = requirePin = true;
    else if (scenario == "no_sim" || scenario == "retry_after_no_sim")
        noSim = true;
    else if (scenario == "registration_timeout")
        attachedToNetwork = false;
    else if (scenario == "link_timeout")
        connectedToNetwork = false;
    else if (scenario == "success")
    {
        config.ppp_pin[0] = 0;
        consolePermitted = ARDUINO_USB_CDC_ON_BOOT;
    }
    else if (scenario == "no_mutex")
        mutexAvailable = false;

    const PppReason why = PPPOS_Start(config.ppp_serial);
    const auto any = [&](std::initializer_list<const char *> names) {
        for (const char *name : names)
            if (scenario == name)
                return true;
        return false;
    };
    const PppReason expected =
        any({"busy"}) ? PppReason::SettingsBusy
        : any({"disabled"}) ? PppReason::Disabled
        : any({"apn_terminator", "pin_terminator", "invalid_pin", "apn_fail", "pin_fail"}) ? PppReason::BadSettings
        : any({"invalid", "bad_profile", "pre_end", "post_end", "reset_claim", "reset_tag", "setpins_fail",
               "setpins_conflict", "lost_claim", "retry_after_fail"}) ? PppReason::Wiring
        : any({"begin_fail", "begin_fail_low", "reset_lost_begin"}) ? PppReason::NoModem
        : any({"no_sim", "retry_after_no_sim"}) ? PppReason::NoSim
        : any({"registration_timeout"}) ? PppReason::NoNetwork
        : any({"link_timeout"}) ? PppReason::NoSession
        : PppReason::None;
    assert(why == expected);
    if (why == PppReason::SettingsBusy)
        expectState("waiting", "settings_busy", 30);
    else if (why == PppReason::Disabled)
        expectState("off", "disabled", -1);
    else if (why == PppReason::None)
        expectState("online", "", -1);
    else
        expectState("waiting", fw::network::pppReasonName(why), fw::network::pppRetriesSoon(why) ? 60 : 600);

    if (scenario == "busy" || scenario == "disabled" || scenario == "invalid" ||
        scenario == "apn_terminator" || scenario == "pin_terminator" ||
        scenario == "invalid_pin" || scenario == "bad_profile" || scenario == "pre_end")
        expectNoIo();
    else if (scenario == "post_end")
    {
        assert(endCount == 1 && resetCount == 0);
        expectNotStarted();
    }
    else if (scenario == "reset_claim" || scenario == "reset_tag")
    {
        assert(writeCount == 0 && pins[wiring.aux].type == ESP32_BUS_TYPE_INIT);
        expectNotStarted();
    }
    else if (scenario == "reset_lost_begin")
    {
        // A claim lost during begin must survive the adapter teardown.
        assert(beginCount == 1 && writeCount == 2);
        assert(endCount == 2 && !modemRunning && baudCount == 0 && commands.empty());
        assert(pins[wiring.tx].type == ESP32_BUS_TYPE_INIT && pins[wiring.rx].type == ESP32_BUS_TYPE_INIT);
        assert(pins[wiring.aux].type == ESP32_BUS_TYPE_UART_RX && pins[wiring.aux].bus == &pins);
        timeMs += 31000;
        PPPOS_Start(config.ppp_serial);
        assert(beginCount == 1 && endCount == 2);
        assert(pins[wiring.aux].type == ESP32_BUS_TYPE_UART_RX && pins[wiring.aux].bus == &pins);
    }
    else if (scenario == "apn_fail" || scenario == "pin_fail")
    {
        assert(resetCount == 0);
        expectNotStarted();
    }
    else if (scenario == "setpins_fail" || scenario == "lost_claim" || scenario == "retry_after_fail")
    {
        expectNotStarted();
        assert(endCount == 2 && pins[wiring.tx].type == ESP32_BUS_TYPE_INIT);
        assert(writeCount == 0 && pins[wiring.aux].type == ESP32_BUS_TYPE_INIT);
        if (scenario == "retry_after_fail")
        {
            failPins = false;
            timeMs += 31000;
            PPPOS_Start(config.ppp_serial);
            assert(endCount == 3 && beginCount == 1 && modeCount == 1);
            assert(writeCount == 2);
        }
    }
    else if (scenario == "setpins_conflict")
    {
        expectNotStarted();
        assert(endCount == 1 && pins[wiring.rx].type == ESP32_BUS_TYPE_UART_RX);
        assert(pins[wiring.aux].type == ESP32_BUS_TYPE_INIT);
        timeMs += 31000;
        PPPOS_Start(config.ppp_serial);
        assert(endCount == 1 && pins[wiring.rx].type == ESP32_BUS_TYPE_UART_RX);
    }
    else if (scenario == "begin_fail" || scenario == "begin_fail_low")
    {
        assert(beginCount == 1 && endCount == 2);
        assert(resetCount == 1 && writeCount == 2 && count("low") == 1 && count("high") == 1);
        assert(pins[wiring.tx].type == ESP32_BUS_TYPE_INIT && pins[wiring.rx].type == ESP32_BUS_TYPE_INIT);
        assert(pins[wiring.aux].type == ESP32_BUS_TYPE_INIT);
        assert(strcmp(fw::network::modemInfo().manufacturer, "Not found modem") == 0);
    }
    else if (scenario == "no_sim" || scenario == "retry_after_no_sim")
    {
        assert(beginCount == 1 && endCount == 1 && modeCount == 0);
        assert(strcmp(fw::network::modemInfo().oper, "No SIM") == 0);
        assert(fw::network::modemInfo().rssi == -127);
        if (scenario == "retry_after_no_sim")
        {
            noSim = false;
            timeMs += 31000;
            PPPOS_Start(config.ppp_serial);
            assert(endCount == 2 && beginCount == 2 && modeCount == 1);
            assert(fw::network::modemInfo().rssi == -73 && writeCount == 4);
        }
    }
    else if (scenario == "registration_timeout" || scenario == "link_timeout")
    {
        assert(endCount == 1 && beginCount == 1);
        assert(modeCount == (scenario == "registration_timeout" ? 0u : 2u));
        if (scenario == "registration_timeout")
            assert(timeMs == 1000 + 500 + 100 + 29 * 100);
    }
    else
    {
        assert(endCount == 1 && beginCount == 1 && baudCount == 1 && modeCount == 1);
        assert(fw::network::modemInfo().rssi == -73);
        // What the rest of the firmware reads of the modem.
        assert(fw::network::modemRssi() == -73 && !strcmp(fw::network::modemInfo().imei, "sample"));
        assert(fw::network::modemUp() == linkConnected);
        // Only what the owner publishes: a reader never asks the driver.
        linkConnected = false;
        assert(fw::network::modemUp());
        callerService();
        assert(!fw::network::modemUp() && endCount == 1);
        expectState("waiting", "link_lost", 60);
        callerLostIp();
        callerService();
        expectState("waiting", "link_lost", 60);
        linkConnected = true; // It comes back by itself.
        callerService();
        assert(fw::network::modemUp() && endCount == 1);
        expectState("online", "", -1);
        if (scenario == "no_reset")
            assert(resetCount == 0 && writeCount == 0 && timeMs == 1000 + 500 + 1000);
        else
            assert(resetCount == 1 && writeCount == 2 && count("low") == 1 && count("high") == 1);
        assert(commands.front() == "AT+QGPSCFG=\"outport\",\"uartdebug\"");
        assert(count("cmd") >= 11);
        if (scenario == "success")
            assert((Serial.writes > 0) == consolePermitted);
        if (scenario == "cooldown")
        {
            assert(PPPOS_Start(config.ppp_serial) == PppReason::Cooldown);
            assert(endCount == 1 && beginCount == 1);
            expectState("online", "", -1); // The session goes on.
        }
    }
    assert(!settingsHeld);
}
