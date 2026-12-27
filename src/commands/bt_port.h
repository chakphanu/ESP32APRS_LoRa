#pragma once

// The serial port over Bluetooth of the chip: classic Bluetooth on the first ESP32, the Nordic
// UART service over BLE on the later ones. For bt.cpp only.
#include "at_command.h"
#include "commands/ble_power.h"
#include "config.h"
#ifdef CONFIG_IDF_TARGET_ESP32
#include <BluetoothSerial.h>
// Core 4 drops BluetoothSerial. The ESP32 keeps it until then, without the note in every build.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
extern BluetoothSerial SerialBT;
#pragma GCC diagnostic pop
#else
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
#include <nimble/nimble/host/include/host/ble_esp_gatt.h>
#include <nvs.h>
#include <atomic>
#include "config_persistence.h"
#endif

namespace {

#ifdef CONFIG_IDF_TARGET_ESP32
auto &port() { return SerialBT; }
bool linked() { return true; }
uint32_t inputSession(bool *afterGap = nullptr)
{
    if (afterGap)
        *afterGap = false;
    return 0;
}
int readForSession(uint32_t) { return SerialBT.read(); }
size_t replyLimit() { return atReplyLimit; }
// The library queues the bytes itself.
constexpr unsigned sendRetries = 0;
// Nothing calls SerialBT.begin() yet.
bool startPort() { return true; }
void servicePort() {}
#else
std::atomic<bool> portStarted{false};
auto &port() { return NuSerial; }
bool linked() { return portStarted && NuSerial.isConnected(); }
uint32_t inputSession(bool *afterGap = nullptr) { return NuSerial.inputSession(afterGap); }
int readForSession(uint32_t session) { return NuSerial.readForSession(session); }

// Bytes that one notification delivers to every peer that is sent to. BLE cuts the rest.
size_t replyLimit()
{
    const NimBLEServer *server = NimBLEDevice::getServer();
    if (!server)
        return 0;
    constexpr size_t notifyHeader = 3;
    size_t limit = BLE_ATT_ATTR_MAX_LEN;
    for (const uint16_t peer : server->getPeerDevices())
    {
        if (!NordicUARTService::serves(peer))
            continue;
        const size_t mtu = server->getPeerMTU(peer);
        const size_t room = mtu > notifyHeader ? mtu - notifyHeader : 0;
        limit = room < limit ? room : limit;
    }
    return limit;
}

// Waits of 10 ms for a notification buffer of the stack, for one line or frame.
constexpr unsigned sendRetries = 10;

// Asks a phone to pair as soon as it connects. An app that only reads writes nothing that
// would ask for it, and is sent nothing without.
struct PairOnConnect : NimBLEServerCallbacks
{
    void onConnect(NimBLEServer *, NimBLEConnInfo &peer) override
    {
        if (NordicUARTService::requireAuthentication)
            NimBLEDevice::startSecurity(peer.getConnHandle());
    }
};

// Each wrong PIN tells its sender one more of the 20 bits, so a few are the most to allow.
constexpr unsigned wrongPinLimit = 5;
std::atomic<unsigned> wrongPins{0}; // Since the last change of the PIN, also across restarts.

// What the flash knows of the PIN: the one that the bonds belong to, and how often it was missed.
// A restart or a new settings file must neither forgive wrong PINs nor keep the phones of an old one.
struct PinRecord
{
    uint32_t pin, wrong;
};
constexpr char pinSpace[] = "bt-pin", pinEntry[] = "used";

bool readPinRecord(PinRecord &out)
{
    nvs_handle_t flash;
    if (nvs_open(pinSpace, NVS_READONLY, &flash) != ESP_OK)
        return false;
    size_t size = sizeof(out);
    const bool read = nvs_get_blob(flash, pinEntry, &out, &size) == ESP_OK && size == sizeof(out);
    nvs_close(flash);
    return read;
}

void writePinRecord(const PinRecord &record)
{
    nvs_handle_t flash;
    bool written = false;
    if (nvs_open(pinSpace, NVS_READWRITE, &flash) == ESP_OK)
    {
        written = nvs_set_blob(flash, pinEntry, &record, sizeof(record)) == ESP_OK && nvs_commit(flash) == ESP_OK;
        nvs_close(flash);
    }
    if (!written)
        log_w("The state of the Bluetooth PIN is not saved");
}

// Before the service is offered with this PIN. Another one than the last ends all bonds.
void takePin(uint32_t pin)
{
    PinRecord last;
    if (readPinRecord(last) && last.pin == pin)
    {
        wrongPins = last.wrong;
        return;
    }
    wrongPins = 0;
    // The bonds first: without the record the next start tries again.
    if (NimBLEDevice::deleteAllBonds())
        writePinRecord({pin, 0});
    else
        log_w("The phones of the old Bluetooth PIN are not forgotten");
}

// One that nobody knows. The phones that have paired have keys of their own.
void refusePairing()
{
    NimBLEDevice::setSecurityPasskey(esp_random() % 1000000);
    log_w("Too many wrong Bluetooth PINs: no new phone can pair until the PIN is changed");
}

struct ServiceSettings
{
    uint32_t pin;
    char uuid[sizeof(config.bt_uuid)], send[sizeof(config.bt_uuid_tx)], receive[sizeof(config.bt_uuid_rx)];
};
// What the stack runs with. taskNetwork starts the port, from then on only taskAPRS.
ServiceSettings offered;

// In the host task. A pairing that the phone gives up is no wrong PIN.
int countWrongPins(ble_gap_event *event, void *)
{
    if (event->type != BLE_GAP_EVENT_ENC_CHANGE ||
        event->enc_change.status != BLE_HS_SM_US_ERR(BLE_SM_ERR_CONFIRM_MISMATCH) || wrongPins >= wrongPinLimit)
        return 0;
    const unsigned wrong = ++wrongPins;
    if (wrong >= wrongPinLimit)
        refusePairing();
    writePinRecord({offered.pin, wrong}); // At most as often as the limit for each PIN.
    return 0;
}

ServiceSettings serviceSettings()
{
    ServiceSettings now;
    now.pin = config.bt_pin;
    memcpy(now.uuid, config.bt_uuid, sizeof(now.uuid));
    memcpy(now.send, config.bt_uuid_tx, sizeof(now.send));
    memcpy(now.receive, config.bt_uuid_rx, sizeof(now.receive));
    return now;
}

bool reopening = false;
int8_t powerInUse;

void applyPower()
{
    powerInUse = config.bt_power;
    if (!NimBLEDevice::setPower(fw::ble::txPower(powerInUse)))
        log_w("Bluetooth keeps its transmit power");
}

bool retryPending = false;
uint32_t lastServiceFailure;

bool deferService()
{
    retryPending = true;
    lastServiceFailure = millis();
    return false;
}

// NimBLE 2.6 adds to the table sizes on every registration attempt, even
// failed ones. Reset detaches the entries and checks for active GAP users.
// Only after that may stop free the storage and zero the resource counts.
bool clearGatt(NimBLEServer *server)
{
    if (server->getConnectedCount() || ble_gatts_reset() != 0)
        return false;
    ble_gatts_stop();
    return true;
}

bool advertiseService()
{
    if (NuSerial.begin_uuid(offered.uuid, offered.send, offered.receive, 115200))
        return true;
    if (NuSerial.registrationPending())
        log_w("BLE GATT registration failed");
    else
        log_w("BLE advertising failed");
    return deferService();
}

// Offers the service, protected if there is a PIN. No phone may be connected.
bool openService(const ServiceSettings &next)
{
    offered = next;
    const bool ask = offered.pin > 0;
    NimBLEDevice::setSecurityAuth(ask, ask, ask); /** bonding, MITM, BLE secure connections */
    NimBLEDevice::setSecurityIOCap(ask ? BLE_HS_IO_DISPLAY_ONLY : BLE_HS_IO_NO_INPUT_OUTPUT);
    takePin(offered.pin);
    if (ask && wrongPins >= wrongPinLimit)
        refusePairing();
    else if (ask)
        NimBLEDevice::setSecurityPasskey(offered.pin);
    NordicUARTService::requireAuthentication = ask;
    return advertiseService();
}

bool initializePort()
{
    if (!NimBLEDevice::init(config.bt_name))
    {
        log_w("BLE initialization failed");
        return false;
    }
    // NimBLE owns these singletons. An incomplete attempt can reuse them
    // without registering a second service or leaving a dangling callback.
    auto *advertising = NimBLEDevice::getAdvertising();
    auto *server = NimBLEDevice::createServer();
    if (!advertising || !server || !NimBLEDevice::setCustomGapHandler(countWrongPins))
    {
        log_w("BLE server setup failed");
        return false;
    }
    applyPower();
    // Leave room for the service UUID in the advertisement.
    advertising->enableScanResponse(true);
    advertising->setName(config.bt_name);
    static PairOnConnect pairing;
    server->setCallbacks(&pairing, false);
    return openService(serviceSettings());
}

// A changed PIN also supersedes an advertisement waiting for a retry.
bool refreshService()
{
    if (retryPending)
    {
        if (uint32_t(millis() - lastServiceFailure) < 5000)
            return false;
        retryPending = false;
    }

    // Recover a failed registration first. Even when the PIN has changed
    // NimBLE needs a handle to remove the service. Do not advertise it yet.
    if (NuSerial.registrationPending() &&
        (!clearGatt(NimBLEDevice::getServer()) || !NuSerial.registerPendingService()))
        return deferService();

    if (config.bt_pin == offered.pin && !reopening)
        return !NuSerial.advertisingPending() || advertiseService();
    reopening = true; // Finish removing the service even if the old PIN returns.
    NimBLEServer *server = NimBLEDevice::getServer();
    server->advertiseOnDisconnect(false);
    if (!NimBLEDevice::stopAdvertising())
        return deferService();
    if (server->getConnectedCount())
    {
        NuSerial.disconnect();
        return false; // They are gone on a later pass.
    }
    ServiceSettings next;
    {
        const fw::settings::Read read;
        if (!read)
            return false; // An edit is under way. Try on the next pass.
        next = serviceSettings();
    }
    NuSerial.stop();
    // Only a start without a connected phone forgets the old service.
    if (!clearGatt(server) || !server->start() || server->getServiceByUUID(offered.uuid))
        return deferService();
    reopening = false;
    return openService(next);
}

bool startPort()
{
    // Only taskNetwork owns startup. A light sleep recreates just this task.
    if (portStarted)
        return true;
    const bool ready = reopening || NuSerial.advertisingPending() ? refreshService() : initializePort();
    if (ready)
        portStarted = true; // Transfer ownership to taskAPRS only after advertising.
    return ready;
}

void servicePort()
{
    if (!portStarted)
        return;
    if (config.bt_power != powerInUse)
        applyPower();
    refreshService();
}
#endif

} // namespace
