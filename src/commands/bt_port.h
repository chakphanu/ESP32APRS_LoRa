#pragma once

// The serial port over Bluetooth of the chip: classic Bluetooth on the first ESP32, the Nordic
// UART service over BLE on the later ones. For bt.cpp only.
#include "at_command.h"
#include "commands/ble_power.h"
#include "config.h"
#ifdef CONFIG_IDF_TARGET_ESP32
#include <BluetoothSerial.h>
extern BluetoothSerial SerialBT;
#else
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
#include <nimble/nimble/host/include/host/ble_esp_gatt.h>
#include <atomic>
#include "config_persistence.h"
#endif

namespace {

#ifdef CONFIG_IDF_TARGET_ESP32
auto &port() { return SerialBT; }
bool linked() { return true; }
size_t replyLimit() { return atReplyLimit; }
// The library queues the bytes itself.
constexpr unsigned sendRetries = 0;
// Nothing calls SerialBT.begin() yet.
void startPort() {}
void servicePort() {}
#else
auto &port() { return NuSerial; }
bool linked() { return NuSerial.isConnected(); }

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
std::atomic<unsigned> wrongPins{0}; // Since the start or the last change of the PIN.

// In the host task. A pairing that the phone gives up is no wrong PIN.
int countWrongPins(ble_gap_event *event, void *)
{
    if (event->type != BLE_GAP_EVENT_ENC_CHANGE ||
        event->enc_change.status != BLE_HS_SM_US_ERR(BLE_SM_ERR_CONFIRM_MISMATCH) || ++wrongPins < wrongPinLimit)
        return 0;
    // One that nobody knows. The phones that have paired have keys of their own.
    NimBLEDevice::setSecurityPasskey(esp_random() % 1000000);
    log_w("Too many wrong Bluetooth PINs: no new phone can pair until the PIN is changed or the device restarts");
    return 0;
}

struct ServiceSettings
{
    uint32_t pin;
    char uuid[sizeof(config.bt_uuid)], send[sizeof(config.bt_uuid_tx)], receive[sizeof(config.bt_uuid_rx)];
};
ServiceSettings serviceSettings()
{
    ServiceSettings now;
    now.pin = config.bt_pin;
    memcpy(now.uuid, config.bt_uuid, sizeof(now.uuid));
    memcpy(now.send, config.bt_uuid_tx, sizeof(now.send));
    memcpy(now.receive, config.bt_uuid_rx, sizeof(now.receive));
    return now;
}

// What the stack runs with. taskNetwork starts the port, from then on only taskAPRS.
std::atomic<bool> portStarted{false};
ServiceSettings offered;
bool reopening = false;
int8_t powerInUse;

void applyPower()
{
    powerInUse = config.bt_power;
    if (!NimBLEDevice::setPower(fw::ble::txPower(powerInUse)))
        log_w("Bluetooth keeps its transmit power");
}

// Offers the service, protected if there is a PIN. No phone may be connected.
void openService(const ServiceSettings &next)
{
    offered = next;
    const bool ask = offered.pin > 0;
    NimBLEDevice::setSecurityAuth(ask, ask, ask); /** bonding, MITM, BLE secure connections */
    NimBLEDevice::setSecurityIOCap(ask ? BLE_HS_IO_DISPLAY_ONLY : BLE_HS_IO_NO_INPUT_OUTPUT);
    if (ask)
        NimBLEDevice::setSecurityPasskey(offered.pin);
    wrongPins = 0;
    NordicUARTService::requireAuthentication = ask;
    NuSerial.begin_uuid(offered.uuid, offered.send, offered.receive, 115200);
}

void startPort()
{
    // Initialize BLE stack and Nordic UART service
    NimBLEDevice::init(config.bt_name);
    applyPower();
    // An advertisement has no room for the service UUID and a name of more than 8 bytes. Apps
    // look for the UUID, so the name goes to the scan response.
    NimBLEDevice::getAdvertising()->enableScanResponse(true);
    NimBLEDevice::getAdvertising()->setName(config.bt_name);
    static PairOnConnect pairing;
    NimBLEDevice::createServer()->setCallbacks(&pairing, false);
    NimBLEDevice::setCustomGapHandler(countWrongPins);
    openService(serviceSettings());
    portStarted = true;
}

// Takes over a new PIN or power without a restart. The PIN decides how the service is made and
// who may use it, so every phone has to leave first, and those that have paired to pair again.
void servicePort()
{
    if (!portStarted)
        return;
    if (config.bt_power != powerInUse)
        applyPower();
    if (config.bt_pin == offered.pin && !reopening)
        return;
    reopening = true; // Until it is offered again, even if the old PIN returns meanwhile.
    NimBLEServer *server = NimBLEDevice::getServer();
    server->advertiseOnDisconnect(false);
    NimBLEDevice::stopAdvertising();
    if (!server->getPeerDevices().empty())
    {
        NuSerial.disconnect();
        return; // They are gone on a later pass.
    }
    ServiceSettings next;
    {
        const fw::settings::Read read;
        if (!read)
            return; // An edit is under way. Try on the next pass.
        next = serviceSettings();
    }
    NuSerial.stop();
    // The stack makes its table larger at every start, unless it is given up. The entries first:
    // they lie in the memory that the second call frees.
    if (ble_gatts_reset() != 0)
        return;
    ble_gatts_stop();
    server->start(); // Only this forgets the old service, and not while a phone is connected.
    if (server->getServiceByUUID(offered.uuid))
        return;
    NimBLEDevice::deleteAllBonds();
    openService(next);
    reopening = false;
    log_d("Bluetooth uses the new PIN");
}
#endif

} // namespace
