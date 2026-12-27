#include "commands/bt.h"

#include "aprs/packet.h"
#include "aprs/station.h"
#include "aprs/tx.h"
#include "at_command.h"
#include "config.h"
#include "bt_port.h"
#include "tnc_line.h"
#include <cstring>
#include <utility>

#ifdef CONFIG_IDF_TARGET_ESP32
// Core 4 drops BluetoothSerial. The ESP32 keeps it until then, without the note in every build.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wdeprecated-declarations"
BluetoothSerial SerialBT;
#pragma GCC diagnostic pop
#endif

bool bluetooth_init()
{
    return !config.bt_master || startPort();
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
void readTncLines(fw::tnc::LineAssembler &line, uint32_t session, bool &discard)
{
    const uint32_t now = millis();
    for (int left = bytesPerPass; left > 0; --left)
    {
        const int c = readForSession(session);
        if (c < 0)
        {
            if (line.idle(now) && session == inputSession())
                sendLineToAir(line.data(), line.size());
            break;
        }
        if (discard)
        {
            if (c == '\r' || c == '\n')
                discard = false;
            continue;
        }
        if (line.feed(static_cast<char>(c), now, false) && session == inputSession())
            sendLineToAir(line.data(), line.size());
    }
}

// One AT line per pass. A BLE write holds at most 512 bytes. Accept the
// same amount of text across several writes, plus CR LF. As a TNC2 line it ends
// with CR or LF, or after a second of silence, since some apps send no end.
struct AtLine
{
    char text[512];
    size_t length = 0;
    uint32_t first = 0, last = 0;
    bool discard = false;

    void reset()
    {
        length = 0;
        discard = false;
    }

    // False if there was nothing to run.
    bool commit(uint32_t session)
    {
        const size_t size = discard ? 0 : length;
        reset();
        if (!size || session != inputSession() || !linked() || !config.at_cmd_bluetooth)
            return false;
        answer(size);
        return true;
    }

    void service(uint32_t session)
    {
        const uint32_t now = millis();
        if (length && (!config.at_cmd_bluetooth || now - first >= 5000))
            discard = true;
        if (length && now - last >= lineSilenceMs && commit(session))
            return;
        const int waiting = port().available();
        for (int i = 0; i < waiting && i < bytesPerPass; ++i)
        {
            const int byte = readForSession(session);
            if (byte < 0)
                return;
            if (!config.at_cmd_bluetooth)
                discard = true;
            if (byte == '\r' || byte == '\n')
            {
                if (!length && !discard)
                    continue; // The LF of CR LF, or an empty line.
                commit(session);
                return;
            }
            if (!length)
                first = now;
            last = now;
            if (!byte)
                discard = true;
            if (discard)
                continue;
            if (length < sizeof(text))
                text[length++] = static_cast<char>(byte);
            else
                discard = true;
        }
    }

    void answer(size_t size)
    {
        String cmd(text, size);
        if (cmd.length() != size)
            return;
        cmd.trim();
        if (!cmd.length())
            return;
        const String ret = handleATCommand(std::move(cmd), AtSource::Bluetooth, replyLimit());
        if (ret != "")
            port().println(ret);
        // Never log the value or the answer.
        log_d("Bluetooth AT reply: %u bytes", unsigned(ret.length()));
    }
};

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
    static AtLine at;
    static uint32_t previousSession = 0;
    static bool discardTnc = false;
    servicePort();
    bool afterGap;
    const uint32_t session = inputSession(&afterGap);
    const bool changed = previousSession != session;
    previousSession = session;
    const bool open = config.bt_master && linked();
    // A lost write can cut a line even when its prefix never reached us.
    // Wait for a delimiter in that case. A new connection starts clean.
    if (changed || !open || config.bt_mode != 3)
    {
        at.reset();
        at.discard = changed && afterGap;
    }
    if (changed || !open || config.bt_mode != 1)
    {
        line.reset();
        discardTnc = changed && afterGap;
    }
    if (changed || !open || config.bt_mode != 2)
        kiss.discardPartialFrame(); // Ignores bytes until FEND.
    if ((changed && !afterGap) || !open)
        lineCut = false; // The next connection owes no line end.
    // Only the modes 1 to 3 read. Without them or without a link the port is emptied: what
    // stays there reaches the next reader, and hangs the host task in the next write.
    if (!open || config.bt_mode < 1 || config.bt_mode > 3)
    {
        for (int left = bytesPerPass; left > 0 && readForSession(session) >= 0; --left)
        {
        }
        return;
    }
    if (config.bt_mode == 1)
    { // TNC2RAW MODE
        readTncLines(line, session, discardTnc);
        return;
    }
    if (config.bt_mode == 3)
    {
        at.service(session);
        return;
    }
    if (!port().available())
        return;
    log_d("Bluetooth RX Data: %d Byte", port().available());
    if (config.bt_mode == 2)
    { // KISS MODE
        const size_t length = port().available();
        for (size_t i = 0; i < length; i++)
        {
            const int byte = readForSession(session);
            // FEND can dispatch the frame synchronously.
            if (byte < 0 || (byte == FEND && session != inputSession()))
                break;
            kiss.feed(static_cast<uint8_t>(byte));
        }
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
