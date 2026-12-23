#include "commands/bt.h"

#include "aprs/station.h"
#include "aprs/tx.h"
#include "at_command.h"
#include "config.h"
#include "bt_port.h"
#include "tnc_line.h"
#include <cstring>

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

namespace {

// A whole line or KISS frame of a phone is shorter; the rest waits for the next pass.
constexpr int bytesPerPass = 1024;
// Some apps and terminals send a line without CR or LF.
constexpr uint32_t lineSilenceMs = 1000;

void sendLineToAir(const fw::tnc::LineAssembler &line)
{
    // The queue reads a C string, so the header must be whole up to the first NUL.
    const size_t length = strnlen(line.data(), line.size());
    fw::aprs::Tnc2Payload payload;
    char call[10];
    if (fw::tnc::tncPacket({line.data(), length}, payload, call))
        pkgTxPush(line.data(), length, 1, fw::aprs::igateChannels());
}

// Takes what has arrived, without waiting.
void readTncLines(fw::tnc::LineAssembler &line)
{
    const uint32_t now = millis();
    for (int left = bytesPerPass; left > 0; --left)
    {
        const int c = port().read();
        if (c < 0)
        {
            if (line.idle(now))
                sendLineToAir(line);
            break;
        }
        if (line.feed(static_cast<char>(c), now, false))
            sendLineToAir(line);
    }
}

} // namespace

void serviceBluetooth()
{
    // Only taskAPRS. What they hold belongs to one connection and one mode.
    static KissParser kiss;
    static fw::tnc::LineAssembler line(lineSilenceMs, true);
    const bool open = config.bt_master && linked();
    if (!open || config.bt_mode != 1)
        line.reset();
    if (!open || config.bt_mode != 2)
        kiss.discardPartialFrame();
    if (!open)
    { // Unread bytes must not reach the next connection.
        for (int left = bytesPerPass; left > 0 && port().read() >= 0; --left)
        {
        }
        return;
    }
    if (config.bt_mode == 1)
    { // TNC2RAW MODE
        readTncLines(line);
        return;
    }
    if (!port().available())
        return;
    log_d("Bluetooth RX Data: %d Byte", port().available());
    if (config.bt_mode == 2)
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
