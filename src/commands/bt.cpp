#include "commands/bt.h"

#include "aprs/packet.h"
#include "aprs/station.h"
#include "aprs/tx.h"
#include "at_command.h"
#include "config.h"
#include "bt_port.h"
#include "tnc_line.h"
#include <cstring>

#ifdef CONFIG_IDF_TARGET_ESP32
// Core 4 drops BluetoothSerial. The ESP32 keeps it until then, without the note in every build.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
BluetoothSerial SerialBT;
#pragma GCC diagnostic pop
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

// A line to the phone was cut and still lacks its end. Only taskAPRS.
bool lineCut = false;

void sendLineToAir(const char *line, size_t size)
{
    // The queue reads a C string, so the header must be whole up to the first NUL.
    const size_t length = strnlen(line, size);
    fw::aprs::Tnc2Payload payload;
    char call[10];
    if (fw::tnc::tncPacket({line, length}, payload, call))
        pkgTxPush(line, length, 1, fw::aprs::igateChannels());
}

// What an app sends in KISS is for the air too, by the same rule as a line. Only taskAPRS.
void sendFrameToAir(const AX25FrameView &frame)
{
    static AX25Msg packet;
    ax25_unpack(packet, frame);
    String line;
    if (packet2Raw(line, packet, 1) > 0) // A short status is a packet too.
        sendLineToAir(line.c_str(), line.length());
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
                sendLineToAir(line.data(), line.size());
            break;
        }
        if (line.feed(static_cast<char>(c), now, false))
            sendLineToAir(line.data(), line.size());
    }
}

// Sends in parts that one notification delivers, in order. False when the stack stays
// without a buffer and the rest has to be given up.
bool sendParts(const uint8_t *data, size_t length, unsigned &retries)
{
    const size_t limit = replyLimit();
    if (!limit)
        return false;
    while (length)
    {
        const size_t part = length < limit ? length : limit;
        if (port().write(data, part) == part)
        {
            data += part;
            length -= part;
        }
        else if (!retries--)
            return false;
        else
            vTaskDelay(10 / portTICK_PERIOD_MS);
    }
    return true;
}

// An app takes a line when its LF has arrived. A cut line gets its LF before the next
// one, so that they are not read as one.
void sendTncLine(const String &tnc2)
{
    static constexpr uint8_t end = '\n';
    unsigned retries = sendRetries;
    if (lineCut && !sendParts(&end, 1, retries))
        return;
    lineCut = !(sendParts(reinterpret_cast<const uint8_t *>(tnc2.c_str()), tnc2.length(), retries) &&
                sendParts(&end, 1, retries));
}

} // namespace

void serviceBluetooth()
{
    // Only taskAPRS. What they hold belongs to one connection and one mode.
    static KissParser kiss(sendFrameToAir);
    static fw::tnc::LineAssembler line(lineSilenceMs, true);
    servicePort();
    const bool open = config.bt_master && linked();
    if (!open || config.bt_mode != 1)
        line.reset();
    if (!open || config.bt_mode != 2)
        kiss.discardPartialFrame();
    if (!open)
        lineCut = false; // The next connection owes no line end.
    // Only the modes 1 to 3 read. Without them or without a link the port is emptied: what
    // stays there reaches the next reader, and hangs the host task in the next write.
    if (!open || config.bt_mode < 1 || config.bt_mode > 3)
    {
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
            sendTncLine(tnc2);
    }
    else if (config.bt_mode == 2)
    { // KISS
        const size_t length = kiss_wrapper(pkg, body);
        // The mark at the start of the next frame ends one that was cut.
        unsigned retries = sendRetries;
        if (linked())
            sendParts(pkg, length, retries);
    }
}
