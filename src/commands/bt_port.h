#pragma once

// The serial port over Bluetooth of the chip: classic Bluetooth on the first ESP32, the Nordic
// UART service over BLE on the later ones. For bt.cpp only.
#include "at_command.h"
#include "config.h"
#ifdef CONFIG_IDF_TARGET_ESP32
#include <BluetoothSerial.h>
extern BluetoothSerial SerialBT;
#else
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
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
        NimBLEDevice::startSecurity(peer.getConnHandle());
    }
};

void startPort()
{
    // Initialize BLE stack and Nordic UART service
    NimBLEDevice::init(config.bt_name);
    // An advertisement has no room for the service UUID and a name of more than 8 bytes. Apps
    // look for the UUID, so the name goes to the scan response.
    NimBLEDevice::getAdvertising()->enableScanResponse(true);
    NimBLEDevice::getAdvertising()->setName(config.bt_name);
    // BLE Auth
    if (config.bt_pin > 0)
    {
        NimBLEDevice::setSecurityAuth(true, true, true); /** bonding, MITM, BLE secure connections */
        NimBLEDevice::setSecurityPasskey(config.bt_pin);
        NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY); /** Display only passkey */
        static PairOnConnect pairing;
        NimBLEDevice::createServer()->setCallbacks(&pairing, false);
        NordicUARTService::requireAuthentication = true;
        log_d("Bluetooth asks for the passkey");
    }
    NuSerial.begin_uuid(config.bt_uuid, config.bt_uuid_tx, config.bt_uuid_rx, 115200);
}
#endif

} // namespace
