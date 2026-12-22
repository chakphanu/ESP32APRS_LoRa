#include "commands/bt.h"

#ifdef BLUETOOTH
#include "aprs/station.h"
#include "aprs/tx.h"
#include "at_command.h"
#include "config.h"
#if defined(CONFIG_IDF_TARGET_ESP32)
#include <BluetoothSerial.h>
extern BluetoothSerial SerialBT;
#else
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
#endif

namespace {

#if defined(CONFIG_IDF_TARGET_ESP32)
auto &port() { return SerialBT; }
bool linked() { return true; }
size_t replyLimit() { return atReplyLimit; }
#else
auto &port() { return NuSerial; }
bool linked() { return NuSerial.isConnected(); }

// Bytes that one notification delivers to every connected peer. BLE cuts the rest.
size_t replyLimit()
{
    const NimBLEServer *server = NimBLEDevice::getServer();
    if (!server)
        return 0;
    constexpr size_t notifyHeader = 3;
    size_t limit = BLE_ATT_ATTR_MAX_LEN;
    for (const uint16_t peer : server->getPeerDevices())
    {
        const size_t mtu = server->getPeerMTU(peer);
        const size_t room = mtu > notifyHeader ? mtu - notifyHeader : 0;
        limit = room < limit ? room : limit;
    }
    return limit;
}
#endif

} // namespace

void bluetooth_init()
{
    if (config.bt_master == true)
    {
#if !defined(CONFIG_IDF_TARGET_ESP32)
        // Initialize BLE stack and Nordic UART service
        NimBLEDevice::init(config.bt_name);
        NimBLEDevice::getAdvertising()->setName(config.bt_name);
        // BLE Auth
        if (config.bt_pin > 0)
        {
            NimBLEDevice::setSecurityAuth(true, true, true); /** bonding, MITM, BLE secure connections */
            NimBLEDevice::setSecurityPasskey(config.bt_pin);
            NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY); /** Display only passkey */
            log_d("Bluetooth asks for the passkey");
        }
        NuSerial.begin_uuid(config.bt_uuid, config.bt_uuid_tx, config.bt_uuid_rx, 115200);
#endif
    }
}

void serviceBluetooth()
{
    static KissParser kiss;
    if (!linked() || !port().available())
        return;
    log_d("Bluetooth RX Data: %d Byte", port().available());
    if (config.bt_mode == 1)
    { // TNC2RAW MODE
        const String line = port().readString();
        pkgTxPush(line.c_str(), line.length(), 1, fw::aprs::igateChannels());
    }
    else if (config.bt_mode == 2)
    { // KISS MODE
        const size_t length = port().available();
        for (size_t i = 0; i < length; i++)
            kiss.feed((uint8_t)port().read());
    }
    else if (config.bt_mode == 3)
    { // AT COMMAND
        String cmd = port().readStringUntil('\n');
        if (!config.at_cmd_bluetooth)
            return; // Read all the same, so that it does not run when the switch goes on.
        cmd.trim();
        const String ret = handleATCommand(cmd.c_str(), AtSource::Bluetooth, replyLimit());
        if (ret != "")
            port().println(ret);
        // Only the name: the value and the answer may hold a password.
        log_d("%.*s answered with %u bytes", int(std::min(std::string_view(cmd.c_str()).find('='), size_t(cmd.length()))), cmd.c_str(), unsigned(ret.length()));
    }
}

void mirrorToBluetooth(uint8_t (&pkg)[KISS_MAX_PACKET_LEN], const AX25Body &body, const String &tnc2, bool hasTnc2)
{
    if (!config.bt_master)
        return;
    if (hasTnc2 && (config.bt_mode == 1 || config.bt_mode == 3))
    {
        if (linked())
            port().write(reinterpret_cast<const uint8_t *>(tnc2.c_str()), tnc2.length());
    }
    else if (config.bt_mode == 2)
    { // KISS
        const size_t length = kiss_wrapper(pkg, body);
        if (linked())
            port().write(pkg, length);
    }
}
#endif
