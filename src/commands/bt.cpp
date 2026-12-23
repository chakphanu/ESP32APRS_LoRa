#include "commands/bt.h"

#include "aprs/station.h"
#include "aprs/tx.h"
#include "at_command.h"
#include "config.h"
#include "bt_port.h"

#ifdef CONFIG_IDF_TARGET_ESP32
BluetoothSerial SerialBT;
#endif

void bluetooth_init()
{
    if (config.bt_master == true)
    {
        startPort();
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
