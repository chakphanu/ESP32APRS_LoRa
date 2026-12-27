#include "commands/serial.h"

#include <Arduino.h>
#include <KISS.h>
#include <string_view>
#include <utility>
#include "app/power_status.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "aprs/uplink.h"
#include "aprs/telemetry_owner.h"
#include "board/bus_pins.h"
#include "bus/serial_target.h"
#include "bus/uart.h"
#include "config_persistence.h"
#include "at_command.h"
#include "main.h"
#include "network/aprs_is.h"
#include "tnc_line.h"

unsigned long timerSerial;
unsigned long timerSerial_old;

static constexpr size_t kExternalTncLineCapacity = 300; // Includes the terminating NUL.
static constexpr int kSerialBytesPerPass = 1024;

// Takes what has arrived, without waiting, up to the end of one line. The rest stays in
// the driver until the next pass, so that AT and the other tasks get their turn.
static bool readTncLine(Stream &port, fw::tnc::LineAssembler &line, bool yaesu)
{
    const uint32_t now = millis();
    for (int left = kSerialBytesPerPass; left > 0; --left)
    {
        const int c = port.read();
        if (c < 0)
        {
            line.idle(now);
            break;
        }
        if (line.feed(static_cast<char>(c), now, yaesu))
            return true;
    }
    return false;
}

static void acceptExternalTncPacket(const char *line, size_t length, bool yaesu)
{
    if (length >= kExternalTncLineCapacity)
        return;
    // Both consumers read a C string and finish before this returns, so the header
    // must be whole up to the first NUL.
    fw::aprs::Tnc2Payload payload;
    char call[10];
    if (!fw::tnc::tncPacket(line, payload, call))
        return;
    if (yaesu)
        log_d("Yaesu Packet: CallSign:%s RAW:%s", call, line);
    const uint16_t type = pkgType(payload.info, payload.end - payload.info);
    // Only taskSerial calls this function.
    static fw::aprs::HistoryWorkspace history;
    pkgListUpdate(history, call, line, type, 1);
    if (!config.rf2inet || !aprsUplinkActive())
        return;
    // Keep the original line in history, but never forward a prefix cut at a NUL.
    const bool allowed = payload.end == line + length &&
                         fw::aprs::uplinkWanted(config.rf2inetFilter, type) &&
                         fw::aprs::acceptTncUplink(payload);
    ++(allowed && aprsWriteLine(line) ? status.rf2inet : status.dropCount);
}

enum class PowerQueryRoute { Drop, LegacyAt, Local };

static PowerQueryRoute powerQueryRoute(fw::bus::SerialEndpoint endpoint)
{
    // Preserve the diagnostic's fail-closed check while settings are being edited.
    fw::settings::SerialSettings selected;
    {
        const fw::settings::Read read;
        if (!read)
            return PowerQueryRoute::Drop;
        selected = fw::settings::serialSettings();
    }
    if (fw::bus::resolveSerialRoute(fw::bus::SerialRole::At, selected.atChannel,
                                    fw::bus::kSerialTarget) != endpoint)
        return PowerQueryRoute::Drop;
    const auto at = fw::bus::serialPort(selected, fw::bus::SerialRole::At, fw::bus::UartDirection::RxTx);
    if (!at || at.endpoint != endpoint)
        return PowerQueryRoute::Drop;
    if (selected.tncEnabled && selected.tncMode > 0 && selected.tncMode < 5 &&
        fw::bus::resolveSerialRoute(fw::bus::SerialRole::Tnc, selected.tncChannel,
                                    fw::bus::kSerialTarget) == endpoint)
        return PowerQueryRoute::LegacyAt;
    return PowerQueryRoute::Local;
}

// A reply and its CRLF leave in one write: USB Serial/JTAG loses lines that take two.
static void writeReply(Stream &port, const char *line, size_t length)
{
    // Short only when no host took the bytes in time. End the cut line, once.
    if (port.write(reinterpret_cast<const uint8_t *>(line), length) < length)
        port.write("\r\n");
}

// Keep the fixed diagnostic buffer outside the legacy AT stack frame.
[[gnu::noinline]]
static void printPowerStatus(Stream &port)
{
    const auto snapshot = fw::power::readLifecycleSnapshot();
    char line[fw::power::kPowerStatusCapacity];
    // Replace the terminating NUL with CR and reserve one byte for LF.
    const size_t length = fw::power::formatPowerStatus(line, sizeof(line) - 1, snapshot);
    if (length)
    {
        line[length] = '\r';
        line[length + 1] = '\n';
        writeReply(port, line, length + 2);
    }
}

static fw::bus::SerialPort localAtPort(const fw::settings::SerialSettings &selected)
{
    if (!selected.atChannel)
        return {};
    return fw::bus::serialPort(selected, fw::bus::SerialRole::At, fw::bus::UartDirection::RxTx);
}

static void answerLocalAt(Stream &port, fw::bus::SerialEndpoint endpoint, std::string_view text)
{
    if (text == "AT+POWERFSM?")
    {
        switch (powerQueryRoute(endpoint))
        {
        case PowerQueryRoute::Drop:
            return;
        case PowerQueryRoute::Local:
            printPowerStatus(port);
            return;
        case PowerQueryRoute::LegacyAt:
            break;
        }
    }
    const auto current = localAtPort(fw::settings::serialSettings());
    if (!current || current.endpoint != endpoint)
        return;
    String cmd(text.data(), text.size());
    if (cmd.length() != text.size())
        return;
    String ret = handleATCommand(std::move(cmd), AtSource::Serial);
    if (ret == "")
        return;
    if (ret.concat("\r\n"))
        writeReply(port, ret.c_str(), ret.length());
    else
        port.println(ret); // No memory to join them.
}

namespace {

// Only taskSerial. A local command fits the same 512 bytes as Bluetooth AT.
// At 1200 baud a full line takes just over four seconds.
struct TerminalInput
{
    static constexpr size_t capacity = 512;
    char text[capacity + 1];
    size_t length = 0;
    uint32_t first = 0, last = 0;
    bool discard = false;

    void reset()
    {
        length = 0;
        discard = false;
    }

    void expire(uint32_t now)
    {
        if (length && (now - first >= 5000 || now - last >= 1000))
            discard = true;
    }

    // Call with nothing waiting. A dropped line that has been quiet this long
    // was noise or is given up, so the next one is heard.
    void forget(uint32_t now)
    {
        if ((length || discard) && now - last >= 5000)
            reset();
    }

    // A cut line stays cut until CR or LF. A timeout never commits a prefix.
    std::string_view feed(int c, uint32_t now)
    {
        if (c == '\r' || c == '\n')
        {
            const size_t size = discard ? 0 : length;
            reset();
            text[size] = 0;
            return {text, size};
        }
        if (!c || length == capacity)
            discard = true;
        last = now;
        if (!discard)
        {
            if (!length)
                first = now;
            text[length++] = static_cast<char>(c);
        }
        return {};
    }
};

// On a shared endpoint there is one reader. Keep the original TNC2 bytes,
// including spaces and callsigns beginning with AT. Stop after a command
// since it can change the routing of the next line.
void serviceTerminal(const fw::bus::SerialPort &at, TerminalInput &input, bool shared)
{
    uint32_t now = millis();
    input.expire(now);
    unsigned packets = 0;
    for (int left = kSerialBytesPerPass; left > 0; --left)
    {
        const int c = at.stream->read();
        if (c < 0)
        {
            input.forget(now);
            return;
        }
        if (c == '\r' || c == '\n')
            input.expire(millis());
        const auto line = input.feed(c, now);
        if (line.empty())
            continue;
        const size_t start = line.find_first_not_of(" \t\v\f");
        if (start == std::string_view::npos)
            continue;
        const auto command = line.substr(start, line.find_last_not_of(" \t\v\f") - start + 1);
        if (!shared || command == "AT" || command.substr(0, 3) == "AT+")
        {
            answerLocalAt(*at.stream, at.endpoint, command);
            return;
        }
        acceptExternalTncPacket(line.data(), line.size(), false);
        if (++packets == 2)
            return;
        now = millis();
    }
}

} // namespace

void taskSerial(void *pvParameters)
{
    static KissParser serialKiss;
    static fw::tnc::LineAssembler serialLine;
    static TerminalInput terminal;
    terminal.reset();
    auto atEndpoint = fw::bus::SerialEndpoint::Disabled;
    bool wasShared = false;
    String raw;
    auto kissEndpoint = fw::bus::SerialEndpoint::Disabled;
    auto lineEndpoint = fw::bus::SerialEndpoint::Disabled;
    int lineMode = 0;
    log_d("Serial task Init");
    fw::bus::initializeTerminalTimeout(fw::settings::serialSettings());
    for (;;)
    {
        timerSerial = micros() - timerSerial_old;
        vTaskDelay(10 / portTICK_PERIOD_MS);
        timerSerial_old = micros();

        const auto selected = fw::settings::serialSettings();
        fw::bus::SerialPort tnc;
        if (selected.tncEnabled && selected.tncMode >= 1 && selected.tncMode <= 3)
            tnc = fw::bus::serialPort(selected, fw::bus::SerialRole::Tnc, fw::bus::UartDirection::Rx);
        const auto currentKiss = tnc && selected.tncMode == 1
                                     ? tnc.endpoint : fw::bus::SerialEndpoint::Disabled;
        if (currentKiss != kissEndpoint)
        {
            serialKiss.discardPartialFrame();
            kissEndpoint = currentKiss;
        }
        fw::bus::SerialPort at;
        if (tnc && selected.tncMode == 2 &&
            fw::bus::sameLocalPort(selected.tncChannel, selected.atChannel, fw::bus::kSerialTarget))
            at = localAtPort(selected);
        const bool shared = at && at.endpoint == tnc.endpoint;
        const int currentMode = tnc && !shared && selected.tncMode > 1 ? selected.tncMode : 0;
        const auto currentLine = currentMode ? tnc.endpoint : fw::bus::SerialEndpoint::Disabled;
        if (currentLine != lineEndpoint || currentMode != lineMode)
        {
            serialLine.reset();
            lineEndpoint = currentLine;
            lineMode = currentMode;
        }

        if (tnc && !shared)
        {
            Stream &port = *tnc.stream;
            if (selected.tncMode == 1)
            { // KISS
                for (int left = kSerialBytesPerPass; left > 0 && port.available(); --left)
                {
                    const int c = port.read();
                    if (c < 0)
                        break;
                    serialKiss.feed(static_cast<uint8_t>(c));
                }
            }
            else if (!readTncLine(port, serialLine, selected.tncMode == 3))
            { // No whole line yet.
            }
            else if (selected.tncMode == 2)
            { // TNC2RAW
                raw.clear();
                raw.concat(serialLine.data(), serialLine.size());

                log_d("Ext TNC2RAW RX:%s", raw.c_str());
                acceptExternalTncPacket(raw.c_str(), raw.length(), false);
            }
            else if (selected.tncMode == 3)
            { // YAESU FTM-350,FTM-400
                String info;
                info.concat(serialLine.data(), serialLine.size());

                //  log_d("Ext Yaesu Packet >> %s",info.c_str());
                const size_t stamp = fw::tnc::yaesuStamp(info.c_str());
                if (stamp != std::string_view::npos)
                {
                    int ed = stamp;
                    raw.clear();
                    raw = info.substring(0, ed);
                    int st = info.indexOf(">:");
                    if (st > ed)
                    {
                        int idx = 0;
                        st += 2;
                        for (int i = 0; i < 5; i++)
                        {
                            if (info.charAt(st + i) == 0x0A || info.charAt(st + i) == 0x0D)
                            {
                                idx++;
                            }
                            else
                            {
                                break;
                            }
                        }
                        st += idx;
                        ed = info.indexOf(0x0D, st + 1);
                        if (ed > info.length())
                            ed = info.length();
                        if (ed > st)
                        {
                            raw += ":" + info.substring(st, ed);
                            acceptExternalTncPacket(raw.c_str(), raw.length(), true);
                        }
                    }
                }
            }
        }

        // KISS and Yaesu own their streams. Never consume their tails as AT.
        // Recheck the route after work on a separate TNC port.
        if (!shared)
        {
            at = localAtPort(fw::settings::serialSettings());
            if (tnc && at.endpoint == tnc.endpoint)
                at = {};
        }
        const auto currentAt = at ? at.endpoint : fw::bus::SerialEndpoint::Disabled;
        if (currentAt != atEndpoint || wasShared != shared)
        {
            terminal.reset();
            atEndpoint = currentAt;
            wasShared = shared;
        }
        if (at)
            serviceTerminal(at, terminal, shared);
    }
}

void initUarts(const fw::bus::ExternalUart &external)
{
    const auto selected = fw::settings::serialSettings();
    fw::bus::initializeUarts(selected, fw::board::reservedSerialPins(), external);
}
