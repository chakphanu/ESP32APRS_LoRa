#include "commands/bt.h"

#ifdef BLUETOOTH
#include "config.h"
#if !defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32C6)
#include <NuSerial.hpp>
#include <NimBLEDevice.h>
#endif
#endif

#ifdef BLUETOOTH
void bluetooth_init()
{
    if (config.bt_master == true)
    {
#if !defined(CONFIG_IDF_TARGET_ESP32) || defined(CONFIG_IDF_TARGET_ESP32C6)
        // Initialize BLE stack and Nordic UART service
        NimBLEDevice::init(config.bt_name);
        NimBLEDevice::getAdvertising()->setName(config.bt_name);
        // BLE Auth
        if (config.bt_pin > 0)
        {
            NimBLEDevice::setSecurityAuth(true, true, true); /** bonding, MITM, BLE secure connections */
            NimBLEDevice::setSecurityPasskey(config.bt_pin);
            NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY); /** Display only passkey */
            log_d("Bluetooth Security: Passkey %d", config.bt_pin);
        }
        NuSerial.begin_uuid(config.bt_uuid, config.bt_uuid_tx, config.bt_uuid_rx, 115200);
#else
#endif
    }
}

#if !defined(CONFIG_IDF_TARGET_ESP32)
size_t bleReplyLimit()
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
#endif
