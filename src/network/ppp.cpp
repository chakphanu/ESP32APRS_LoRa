#include "ppp_control.h"

#include "board/profile.h"
#include "config.h"
#include "config_persistence.h"
#include "bus/uart.h"
#include "network/ppp_uart.h"
#include <PPP.h>
#include <esp32-hal-periman.h>
#include <cstring>
#include <atomic>

namespace {

constexpr auto modem = fw::board::profile.modem == fw::board::Modem::Sim7000 ? PPP_MODEM_SIM7000 : PPP_MODEM_SIM800;
constexpr uint32_t retryMs = 30000;
constexpr uint32_t restartMs = 600000;
std::atomic<uint32_t> restartDeadline{0};

struct PppStartSettings
{
    fw::bus::ExternalUart wiring;
    uint8_t controller;
    bool resetActive;
    uint16_t resetDelay;
    bool gnss;
    char apn[sizeof(config.ppp_apn)];
    char pin[sizeof(config.ppp_pin)];
};

constexpr char resetTag[] = "PPP_MODEM_RST";

bool resetClaimed(int pin)
{
    // Both cores retain the pointer supplied to perimanSetPinBusExtraType.
    return perimanGetPinBusType(pin) == ESP32_BUS_TYPE_GPIO &&
           perimanGetPinBusExtraType(pin) == resetTag;
}

bool prepareResetPin(const PppStartSettings &request)
{
    const int pin = request.wiring.aux;
    if (pin < 0)
    {
        // Keep the startup wait for boards with no hardware reset.
        delay(request.resetDelay);
        delay(1000);
        return true;
    }

    // Do not drive the modem until both UART pins are claimed.
    if (perimanGetPinBusType(pin) != ESP32_BUS_TYPE_INIT)
        return false;
    pinMode(pin, INPUT);
    void *gpio = perimanGetPinBus(pin, ESP32_BUS_TYPE_GPIO);
    if (!gpio || perimanGetPinBusExtraType(pin))
        return false;
    if (!perimanSetPinBusExtraType(pin, resetTag))
    {
        if (perimanGetPinBus(pin, ESP32_BUS_TYPE_GPIO) == gpio && !perimanGetPinBusExtraType(pin))
            perimanClearPinBus(pin);
        return false;
    }
    return resetClaimed(pin);
}

bool pulseReset(const PppStartSettings &request)
{
    const int pin = request.wiring.aux;
    if (pin < 0)
        return true;
    pinMode(pin, request.resetActive ? OUTPUT : OUTPUT_OPEN_DRAIN);
    if (!resetClaimed(pin))
        return false;
    digitalWrite(pin, request.resetActive);
    delay(request.resetDelay);
    if (!resetClaimed(pin))
        return false;
    digitalWrite(pin, !request.resetActive);
    delay(100); // Both PPP drivers wait this long before starting the DCE.
    return true;
}

bool uartClaimed(const fw::bus::ExternalUart &wiring)
{
    return perimanGetPinBus(wiring.tx, ESP32_BUS_TYPE_PPP_TX) == &PPP &&
           perimanGetPinBus(wiring.rx, ESP32_BUS_TYPE_PPP_RX) == &PPP;
}

bool readyToStart(const PppStartSettings &request)
{
    return fw::bus::externalUartApproved(request.controller, request.wiring, true) &&
           uartClaimed(request.wiring) &&
           (request.wiring.aux < 0 || resetClaimed(request.wiring.aux));
}

void releaseResetPin(int pin)
{
    if (pin >= 0 && resetClaimed(pin))
        perimanClearPinBus(pin);
}

void cleanupFailedStart(const PppStartSettings &request)
{
    // PPP retains TX and RX even on a partial setPins failure. If both
    // still belong to PPP, losing the separate reset GPIO cannot block end().
    if (fw::bus::externalUartApproved(request.controller, request.wiring) ||
        uartClaimed(request.wiring))
        PPP.end();
    releaseResetPin(request.wiring.aux);
}

void printModemReply(const char *command)
{
    const String reply = PPP.cmd(command, 10000);
    if (Stream *console = fw::bus::consoleStream())
        console->println(reply);
}

} // namespace

fw::bus::ExternalUart fw::network::modemClaim()
{
    return {config.ppp_rx_gpio, config.ppp_tx_gpio, config.ppp_rst_gpio,
            static_cast<uint32_t>(config.ppp_serial_baudrate),
            ESP32_BUS_TYPE_PPP_RX, ESP32_BUS_TYPE_PPP_TX, &PPP, resetTag, fw::bus::reserveExternalUart};
}

void deferPppRestart(uint32_t delayMs)
{
    restartDeadline.store(static_cast<uint32_t>(millis()) + delayMs, std::memory_order_relaxed);
}

void PppRestart::request(int16_t controller)
{
    // A ping or a disconnected timeout cannot bypass a pending retry.
    if (pendingController_ >= 0)
        return;
    if (controller >= 0 && !PPPOS_Start(controller))
    {
        pendingSince_ = static_cast<uint32_t>(millis());
        pendingController_ = controller;
        return;
    }
    deferPppRestart(restartMs);
}

void PppRestart::service()
{
    const int16_t controller = fw::settings::serialSettings().externalUart;
    if (pendingController_ >= 0)
    {
        if (controller != pendingController_)
        {
            pendingController_ = -1;
            deferPppRestart(restartMs);
        }
        else if (static_cast<uint32_t>(millis()) - pendingSince_ >= retryMs)
        {
            pendingController_ = -1;
            request(controller);
        }
        return;
    }

    if (controller < 0 || PPP.connected())
        return;

    // A scheduled future deadline is at most restartMs away, even at wrap.
    // A much older deadline can remain after a long connected or disabled period.
    const uint32_t remaining = restartDeadline.load(std::memory_order_relaxed) -
                               static_cast<uint32_t>(millis());
    if (remaining == 0 || remaining > restartMs)
    {
        log_d("PPP connection timeout!");
        request(controller);
    }
}

bool PPPOS_Start(int16_t expectedController)
{
    PppStartSettings request;
    {
        const fw::settings::Read read;
        if (!read && fw::settings::editsAvailable())
            return false;
        if (!config.ppp_enable || config.ppp_serial != expectedController)
            return true;

        request.wiring = fw::network::modemClaim();
        request.controller = config.ppp_serial;
        request.resetActive = config.ppp_rst_active;
        request.resetDelay = config.ppp_rst_delay;
        request.gnss = config.ppp_gnss;
        memcpy(request.apn, config.ppp_apn, sizeof(request.apn));
        memcpy(request.pin, config.ppp_pin, sizeof(request.pin));
    }

    // The library duplicates both strings. Validate their bounds and PIN
    // characters here because its PIN validation logs the offending byte.
    if (!memchr(request.apn, 0, sizeof(request.apn)) ||
        !memchr(request.pin, 0, sizeof(request.pin)) ||
        request.pin[strspn(request.pin, "0123456789")] != 0)
    {
        log_d("Invalid modem settings");
        return true;
    }

    static uint32_t lastStartMs = 0;
    static bool startedSinceBoot = false;
    const uint32_t now = static_cast<uint32_t>(millis());
    // Never restart faster than every 30s: the modem needs time to settle
    // and hammering PPP.end()/begin() keeps the event task racing with the
    // netif teardown (which used to assert in on_ppp_notify_phase()).
    if (startedSinceBoot && now - lastStartMs < retryMs)
    {
        log_d("PPP restart skipped, cooldown %lus left",
              static_cast<unsigned long>((retryMs - (now - lastStartMs)) / 1000));
        return true;
    }
    const int reset = request.wiring.aux;
    if (!fw::bus::externalUartApproved(request.controller, request.wiring) ||
        (reset >= 0 && perimanGetPinBusType(reset) != ESP32_BUS_TYPE_INIT && !resetClaimed(reset)))
    {
        log_d("PPP wiring not approved");
        return true;
    }
    lastStartMs = static_cast<uint32_t>(millis());
    startedSinceBoot = true;
    log_d("Starting the modem. It might take a while!");
    PPP.end();
    releaseResetPin(request.wiring.aux);
    resetPppStatus();
    if (!fw::bus::externalUartApproved(request.controller, request.wiring, true))
        return true;

    if (!PPP.setApn(request.apn) || !PPP.setPin(request.pin[0] != 0 ? request.pin : nullptr))
    {
        log_d("Failed to set modem credentials");
        return true;
    }

    if (!fw::bus::externalUartApproved(request.controller, request.wiring, true) ||
        !prepareResetPin(request))
        return true;

    // Core 3.3.13 can call end() inside begin() and clear its reset pin
    // unconditionally. Keep the GPIO here and use the driver's no-pin sync.
    PPP.setResetPin(-1);
    if (!fw::bus::externalUartApproved(request.controller, request.wiring, true) ||
        !PPP.setPins(request.wiring.tx, request.wiring.rx) ||
        !readyToStart(request) || !pulseReset(request) || !readyToStart(request))
    {
        log_d("Failed to claim modem pins");
        cleanupFailedStart(request);
        return true;
    }
    auto details = idleModem;
    log_d("PPP Modem Init...");
    log_d("Using UART %d as PPP interface", request.controller);
    if (PPP.begin(modem, request.controller, 115200) &&
        fw::bus::externalUartApproved(request.controller, request.wiring) &&
        (request.wiring.aux < 0 || resetClaimed(request.wiring.aux)))
    {
        log_d("PPP started successfully");
    }
    else
    {
        log_d("PPP failed to start");
        strcpy(details.manufacturer, "Not found modem");
        publishPppDetails(details);
        cleanupFailedStart(request);
        return true;
    }

    // Configure the modem
    if (request.gnss)
    {
        printModemReply("AT+QGPSCFG=\"outport\",\"uartdebug\""); // Route NMEA output to the debug UART.
        printModemReply("AT+QGPSCFG=\"nmeasrc\",0");             // Disable AT+QGPSGNMEA output.
        printModemReply("AT+QGPSCFG=\"gpsnmeatype\",63");        // Enable all six NMEA sentence types.
        printModemReply("AT+QGPSCFG=\"gnssconfig\",1");          // GPS and BeiDou.
        printModemReply("AT+QGPSCFG=\"autogps\",0");             // Disable GNSS autostart.
        printModemReply("AT+QGPSCFG=\"apflash\",1");             // Enable AP-Flash for faster startup.
        printModemReply("AT+QGPS=1");
    }

    PPP.setBaudrate(request.wiring.baud); // Set the baud rate for the modem
    PPP.cmd("AT+CTZU=1", 10000); // Enable automatic time zone update
    PPP.cmd("AT+QCFG=\"ledmode\",0", 10000);
    snprintf(details.manufacturer, sizeof(details.manufacturer), "%s", PPP.cmd("AT+CGMI", 10000).c_str());
    snprintf(details.model, sizeof(details.model), "%s", PPP.moduleName().c_str());
    snprintf(details.imei, sizeof(details.imei), "%s", PPP.IMEI().c_str());
    publishPppDetails(details);
    log_d("Manufacturer: %s", details.manufacturer);
    log_d("Model: %s", details.model);

    // Verify that a usable SIM is present before bringing the PPP link up.
    // AT+CPIN? returns READY when the SIM is inserted and unlocked; right
    // after a modem reset it can briefly report "SIM busy", so retry for a
    // short while before giving up.
    String simState;
    bool simReady = false;
    bool pinTried = false;
    unsigned long simStart = millis();
    do
    {
        simState = PPP.cmd("AT+CPIN?", 5000);
        simReady = (simState.indexOf("READY") >= 0);
        if (simReady)
            break;
        if (!pinTried && (simState.indexOf("SIM PIN") >= 0) && request.pin[0] != 0)
        {
            pinTried = true;
            log_d("SIM PIN required, unlocking with configured PIN");
            PPP.cmd(String("AT+CPIN=\"") + String(request.pin) + "\"", 5000);
            delay(500);
            continue;
        }
        delay(1000);
    } while ((millis() - simStart) < 15000);

    log_d("SIM ready: %d", simReady);
    if (!simReady)
    {
        const char *simError = "No SIM";
        if (simState.indexOf("SIM PIN") >= 0)
            simError = "SIM PIN";
        else if (simState.indexOf("SIM PUK") >= 0)
            simError = "SIM PUK";
        else if (simState.length() > 0)
            simError = "SIM error";
        log_d("SIM not ready (%s), PPP connection skipped", simError);
        snprintf(details.oper, sizeof(details.oper), "%s", simError);
        publishPppDetails(details);
        return true;
    }

    bool attached = PPP.attached();
    if (!attached)
    {
        int i = 0;
        unsigned int s = millis();
        log_d("Waiting to connect to network");
        while (!attached && ((++i) < 30))
        {
            log_d(".");
            delay(100);
            attached = PPP.attached();
        }
        log_d("%ds", (millis() - s) / 1000.0);
        attached = PPP.attached();
    }

    log_d("Attached: %d", attached);
    log_d("State: %d", PPP.radioState());
    if (attached)
    {
        snprintf(details.oper, sizeof(details.oper), "%s", PPP.operatorName().c_str());
        snprintf(details.imsi, sizeof(details.imsi), "%s", PPP.IMSI().c_str());
        int csq = PPP.RSSI();
        if (csq == 99 || csq < 0)
        {
            details.rssi = -127; // unknown / not detectable
        }
        else
        {
            // 3GPP TS 27.007: CSQ 0..31 -> -113..-51 dBm, 2 dBm per step
            details.rssi = -113 + (2 * csq);
        }
        publishPppDetails(details);
        log_d("Operator: %s", details.oper);
        log_d("CSQ raw: %d, RSSI: %d dBm", csq, details.rssi);
        PPP.started(); // Start the PPP connection
        int ber = PPP.BER();
        if (ber > 0)
        {
            log_d("BER: %i", ber);
            log_d("NetMode: %i", PPP.networkMode());
        }

        log_d("Switching to data mode...");
        PPP.mode(ESP_MODEM_MODE_DATA); // Data and Command mixed mode
        if (!PPP.waitStatusBits(ESP_NETIF_CONNECTED_BIT, 5000))
        {
            log_d("Failed to connect to internet!");
            PPP.mode(ESP_MODEM_MODE_COMMAND); // Switch back to command mode
        }
        else
        {
            log_d("Connected to internet!");
        }
    }
    else
    {
        log_d("Failed to connect to network!");
    }
    return true;
}
