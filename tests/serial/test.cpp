#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <Arduino.h>
#include <KISS.h>
#include "app/power_status.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "commands/serial.h"
#include "board/bus_pins.h"
#include "bus/serial_target.h"
#include "bus/uart.h"
#include "at_command.h"
#include "main.h"
#include "network/aprs_is.h"
#include "stdlib_noniso.h"
#include "config_persistence.h"
#include "serial_mirror.h"
#include "../../src/commands/tnc_line.h"

MockSerial Serial0, Serial1;
#if ARDUINO_USB_CDC_ON_BOOT
MockSerial Serial;
#endif
#if SOC_UART_HP_NUM > 2 || (SOC_UART_NUM > 2 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6))
MockSerial Serial2;
#endif

Configuration config{};
statusType status{};
int nmea_idx;
bool settingsHeld = false;
void (*onLineEnd)() = nullptr;
void (*onReadByte)() = nullptr;
void (*onWriteBytes)() = nullptr;

// ESP32's C library supplies these on the device.
extern "C" char *itoa(int value, char *out, int base)
{
    return ltoa(value, out, base);
}

extern "C" char *utoa(unsigned int value, char *out, int base)
{
    return ultoa(value, out, base);
}

namespace
{
const fw::power::Snapshot initialSnapshot{fw::power::State::Awake, fw::power::Event::Init,
                                         fw::power::Reason::None, fw::fsm::Outcome::Unchanged, 0, 0};
fw::power::Snapshot currentSnapshot = initialSnapshot;

struct Step
{
    std::string input;
    bool rf2inet = true;
    int historyResult = 0;
    bool writeResult = true;
    std::string atInput = "";
    bool settingsAvailable = true;
    void (*onRead)() = nullptr;
    fw::power::Snapshot snapshot = initialSnapshot;
    void (*before)() = nullptr;
    void (*onByte)() = nullptr;
    uint16_t filter = FILTER_ENABLE_ALL;
};

struct StopTask {};
const std::vector<Step> *steps;
MockSerial *inputPort;
size_t iteration;
MockSerial *atPort;
std::vector<std::string> events;
std::vector<std::string> logs;
std::vector<std::string> decodedBodies;
fw::settings::SerialSettings published;
using fw::bus::SerialEndpoint;
using fw::bus::SerialStatus;
using fw::bus::SerialRole;
using fw::bus::UartDirection;
SerialStatus portStatus[static_cast<int>(SerialEndpoint::Tcp) + 1];
unsigned permissions;
unsigned initializationCalls;
fw::bus::ExternalUart initialWiring;
uint64_t initialPins;
unsigned timeoutCalls;
bool settingsAvailable = true;
unsigned settingsReads;
unsigned snapshotReads;
bool uplinkActive = true;
unsigned refusedLines;
unsigned long mockTime;

MockSerial *portFor(int channel)
{
    switch (channel)
    {
    case 1: return &Serial0;
    case 2: return &Serial1;
#if SOC_UART_HP_NUM > 2 || (SOC_UART_NUM > 2 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6))
    case 3: return &Serial2;
#endif
    case 4: return &Serial;
    default: return nullptr;
    }
}

void run(int mode, int channel, const std::vector<Step> &input,
         const std::vector<std::string> &expected, unsigned sent,
         bool at = false, int atChannel = -1, bool extEnabled = true,
         void (*beforeStart)() = nullptr, unsigned filtered = 0)
{
    config.ext_tnc_enable = (!at || atChannel >= 0) && extEnabled;
    config.ext_tnc_mode = mode;
    config.ext_tnc_channel = channel;
    config.at_cmd_uart = atChannel >= 0 ? atChannel : (at ? channel : 0);
    config.uart0_enable = config.uart1_enable = config.uart2_enable = true;
    for (auto &entry : portStatus)
        entry = SerialStatus::Ready;
    if (beforeStart)
        beforeStart();
    fw::settings::publishSerialSettings();
    atPort = portFor(config.at_cmd_uart);
    inputPort = portFor(channel);
    // Feed an unrelated UART if this target has no configured UART.
    if (!inputPort)
        inputPort = &Serial1;
    for (int i = 1; i <= 4; ++i)
        if (auto *port = portFor(i))
        {
            port->input.clear();
            port->output.clear();
            port->consumed.clear();
            port->setTimeout(1000);
            port->writes = 0;
            port->writeLimit = SIZE_MAX;
        }

    steps = &input;
    iteration = 0;
    events.clear();
    logs.clear();
    decodedBodies.clear();
    permissions = timeoutCalls = 0;
    settingsAvailable = true;
    onReadByte = nullptr;
    onWriteBytes = nullptr;
    settingsReads = snapshotReads = 0;
    onLineEnd = nullptr;
    assert(!settingsHeld);
    status.rf2inet = 7;
    status.dropCount = 3;
    refusedLines = 0;
    nmea_idx = 123;
    try
    {
        taskSerial(nullptr);
        assert(false);
    }
    catch (const StopTask &)
    {
    }

    assert(nmea_idx == 123);
    assert(timeoutCalls == 1);
    if (events != expected)
    {
        std::fprintf(stderr, "mode %d channel %d mismatch\n", mode, channel);
        for (const auto &event : events)
            std::fprintf(stderr, "actual: %s\n", event.c_str());
        for (const auto &event : expected)
            std::fprintf(stderr, "expected: %s\n", event.c_str());
        assert(events == expected);
    }
    assert(status.rf2inet == 7 + sent);
    // Filtered lines and failed writes count as drops on a working link.
    assert(status.dropCount == 3 + (uplinkActive ? refusedLines + filtered : 0));
}
}

unsigned long millis()
{
    return ++mockTime;
}

unsigned long micros()
{
    return millis() * 1000;
}

void vTaskDelay(unsigned long ticks)
{
    assert(ticks == 10);
    if (iteration == steps->size())
        throw StopTask{};
    const auto &step = (*steps)[iteration++];
    config.rf2inet = step.rf2inet;
    config.rf2inetFilter = step.filter;
    settingsAvailable = step.settingsAvailable;
    currentSnapshot = step.snapshot;
    if (step.before)
        step.before();
    fw::settings::publishSerialSettings();
    onLineEnd = step.onRead ? +[] {
        (*steps)[iteration - 1].onRead();
        fw::settings::publishSerialSettings();
    } : nullptr;
    onReadByte = step.onByte ? +[] {
        (*steps)[iteration - 1].onByte();
        fw::settings::publishSerialSettings();
    } : nullptr;
    inputPort->input += step.input;
    if (atPort)
        atPort->input += step.atInput;
}

void mockLog(const char *format, ...)
{
    assert(!settingsHeld);
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    logs.emplace_back(text);
}

int pkgListUpdate(fw::aprs::HistoryWorkspace &, const char *call, const char *raw, uint16_t type,
                  bool channel, const rfRxInfoType *rf)
{
    assert(channel && rf == nullptr);
    // History owns its copy of the arguments.
    events.push_back("history:" + std::string(call) + ":" + std::to_string(type) + ":" + raw);
    return (*steps)[iteration - 1].historyResult;
}

bool aprsWriteLine(const char *text)
{
    events.push_back("write:" + std::string(text));
    refusedLines += !(*steps)[iteration - 1].writeResult;
    return (*steps)[iteration - 1].writeResult;
}

bool aprsUplinkActive() { return uplinkActive; }

// Keep the explicit-length overload distinguishable from the C-string API.
bool aprsWriteLine(const char *data, size_t len)
{
    events.push_back("write-length:" + std::string(data, len));
    return (*steps)[iteration - 1].writeResult;
}

void aprs_msg_callback(const AX25FrameView &) {}

void ax25_decode_body(const uint8_t *bytes, size_t length, ax25_callback_t, size_t maxInfoLength)
{
    assert(maxInfoLength == AX25_MAX_INFO_LEN);
    decodedBodies.emplace_back(reinterpret_cast<const char *>(bytes), length);
}

fw::settings::SerialSettings fw::settings::serialSettings()
{
    return published;
}

void fw::settings::publishSerialSettings()
{
    published.uart[0] = {static_cast<uint32_t>(config.uart0_baudrate), config.uart0_rx_gpio, config.uart0_tx_gpio, config.uart0_enable};
    published.uart[1] = {static_cast<uint32_t>(config.uart1_baudrate), config.uart1_rx_gpio, config.uart1_tx_gpio, config.uart1_enable};
    published.uart[2] = {static_cast<uint32_t>(config.uart2_baudrate), config.uart2_rx_gpio, config.uart2_tx_gpio, config.uart2_enable};
    published.tncEnabled = config.ext_tnc_enable;
    published.tncMode = config.ext_tnc_mode;
    published.tncChannel = config.ext_tnc_channel;
    published.atChannel = config.at_cmd_uart;
}

fw::bus::SerialPort fw::bus::serialPort(const fw::settings::SerialSettings &s, SerialRole role, UartDirection direction)
{
    assert(!settingsHeld);
    ++permissions;
    assert(role == SerialRole::At || role == SerialRole::Tnc);
    int channel = s.atChannel;
    if (role == SerialRole::Tnc)
    {
        assert(direction == UartDirection::Rx || direction == UartDirection::Tx);
        channel = s.tncEnabled && s.tncMode >= 1 && s.tncMode <= (direction == UartDirection::Rx ? 3 : 2)
                      ? s.tncChannel : 0;
    }
    else
        assert(direction == UartDirection::RxTx);
    const auto endpoint = resolveSerialRoute(role, channel, kSerialTarget);
    auto *port = portFor(channel);
    const auto status = portStatus[static_cast<int>(endpoint)];
    return {status == SerialStatus::Ready ? port : nullptr, endpoint, status};
}

void fw::bus::initializeUarts(const fw::settings::SerialSettings &s, uint64_t pins, ExternalUart wiring)
{
    ++initializationCalls;
    initialPins = pins;
    initialWiring = wiring;
    assert(s.tncChannel == published.tncChannel && s.atChannel == published.atChannel);
}

uint64_t fw::board::reservedSerialPins() { return uint64_t{1} << 42; }

void fw::bus::initializeTerminalTimeout(const fw::settings::SerialSettings &s)
{
    assert(!settingsHeld);
    ++timeoutCalls;
    assert(s.tncChannel == published.tncChannel && s.tncEnabled == published.tncEnabled);
    // Model the HAL's permission result. Actual timeout admission belongs to
    // the UART owner fixture.
    if (!s.tncEnabled)
        return;
    int channel = s.tncChannel == 2 ? 2 : (s.tncChannel == 1 && ARDUINO_USB_MODE ? 4 : 0);
    const auto endpoint = resolveSerialRoute(SerialRole::Tnc, channel, kSerialTarget);
    if (auto *port = portFor(channel); port && portStatus[static_cast<int>(endpoint)] == SerialStatus::Ready)
        port->setTimeout(10);
}


fw::settings::Read::Read() : held(settingsAvailable)
{
    assert(!settingsHeld);
    ++settingsReads;
    settingsHeld = held;
}

fw::settings::Read::~Read()
{
    assert(settingsHeld == held);
    settingsHeld = false;
}

fw::power::Snapshot fw::power::readLifecycleSnapshot()
{
    assert(!settingsHeld);
    ++snapshotReads;
    return currentSnapshot;
}

String handleATCommand(String cmd, AtSource source, size_t)
{
    assert(source == AtSource::Serial);
    assert(!settingsHeld);
    events.push_back("AT:" + std::string(cmd.c_str()));
    if (cmd == "AT+LONG")
        return String(std::string(atReplyLimit, 'r').c_str());
    if (cmd == "AT+SWITCH")
    {
        config.at_cmd_uart = 2;
        config.ext_tnc_enable = false;
        fw::settings::publishSerialSettings();
    }
    return "OK";
}

static std::string historyEvent(const char *call, uint16_t type, const std::string &raw)
{
    return "history:" + std::string(call) + ":" + std::to_string(type) + ":" + raw;
}

static void runTnc(int mode, int channel, const std::vector<Step> &input,
                   const std::vector<std::string> &expected, unsigned sent, unsigned filtered)
{
    run(mode, channel, input, expected, sent, false, -1, true, nullptr, filtered);
}

static void uplinkRules(int mode, int channel)
{
    const auto check = [=](const std::string &path, const std::string &info, uint16_t type,
                           uint16_t filter, bool forward) {
        const std::string header = "N0CALL>APRS" + path;
        const std::string raw = header + ":" + info;
        Step step{header + (mode == 3 ? " [rx]>:" : ":") + info + "\r"};
        step.filter = filter;
        std::vector<std::string> expected{historyEvent("N0CALL", type, raw)};
        if (forward)
            expected.push_back("write:" + raw);
        runTnc(mode, channel, {step}, expected, forward, !forward);
    };
    check("", ">Ready", FILTER_STATUS, FILTER_MESSAGE, false);
    check("", ">Ready", FILTER_STATUS, 0, false);
    check("", ">Ready", FILTER_STATUS, FILTER_STATUS, true);
    check("", ">NOGATE,RFONLY,TCPIP", FILTER_STATUS, FILTER_ENABLE_ALL, true);
    check("", ":K1ABC    :?APRSP", FILTER_MESSAGE, FILTER_MESSAGE, true);
    check(",RS0ISS-1", ">Ready", FILTER_STATUS, FILTER_ENABLE_ALL, false);
    check(",RS0ISS-1*", ">Ready", FILTER_STATUS, FILTER_ENABLE_ALL, true);
    for (const std::string marker : {"NOGATE", "RFONLY", "TcpIp", "TCPXX", "qAR", "qAO", "I"})
    {
        check(",WIDE1-1," + marker + "*", ">Ready", FILTER_STATUS, FILTER_ENABLE_ALL, false);
        check("", "}RELAY>APRS:}ORIGIN>APRS," + marker + ":>Ready",
              FILTER_THIRDPARTY | FILTER_STATUS, FILTER_ENABLE_ALL, false);
    }
    check("", "}ORIGIN>APRS:?APRSP", FILTER_THIRDPARTY | FILTER_QUERY, FILTER_ENABLE_ALL, false);
    check("", "}ORIGIN>APRS:>Ready", FILTER_THIRDPARTY | FILTER_STATUS, FILTER_STATUS, true);
}

static void tnc2(int channel)
{
    const std::string addr = "N0CALL-10>APRS,WIDE1-1:";
    const std::string ordinary = addr + ">Ready";
    const std::string telemetry = "N0CALL>APRS:T#001,1,2,3,4,5,00000000";
    const std::string query = addr + "?APRSP";
    const std::string maxLine = addr + std::string(299 - addr.size(), 'x');
    const std::string tooLong = maxLine + "x";
    const std::string shortLine = "N0A>B:c";
    const std::string nulLine = ordinary + std::string("\0ignored", 8);

    runTnc(2, channel,
        {{ordinary + "\r"}, {telemetry + "\r", false},
         {ordinary + "\r", true, -1}, {ordinary + "\r", true, 0, false},
         {maxLine + "\r"}, {shortLine + "\r"}, {tooLong + "\r"},
         {nulLine + "\r"}, {ordinary + std::string(300 - ordinary.size(), '\0') + "\r"},
         {query + "\r"}, {""}, {"ABCDEFGHIJ>APRS:too-long-call\r"},
         {"\r"}},
        {historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL", FILTER_TELEMETRY, telemetry),
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         "history:N0CALL-10:0:" + maxLine, "write:" + maxLine,
         "history:N0A:0:" + shortLine, "write:" + shortLine,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary),
         historyEvent("N0CALL-10", FILTER_QUERY, query)},
        4, 2);
    assert(logs.front() == "Serial task Init");
    assert(logs[1] == "Ext TNC2RAW RX:" + ordinary);
}

static void yaesu(int channel)
{
    const std::string prefix = "N0CALL-10>APRS,WIDE1-1";
    const std::string addr = prefix + ":";
    const std::string header = prefix + " [metadata]>:\n\n";
    const std::string ordinary = addr + ">Ready";
    const std::string telemetry = addr + "T#001,1,2,3,4,5,00000000";
    const std::string maxInfo(299 - addr.size(), 'x');
    const std::string shortInfo = "x";
    const std::string tooLong = maxInfo + "x";

    runTnc(3, channel,
        {{header + ">Ready\r"}, {header + "T#001,1,2,3,4,5,00000000\r", false},
         {header + ">Ready\r", true, -1}, {header + ">Ready\r", true, 0, false},
         {header + maxInfo + "\r"}, {header + shortInfo + "\r"},
         {header + tooLong + "\r"},
         {header + ">Ready" + std::string("\0ignored", 8) + "\r"},
         {""}, {"ABCDEFGHIJK>APRS [x]>:ignored\r"}, {"No packet\r"},
         {"N0CALL-10>APRS [x]>:?APRSP\r"}, {"ABCDEFGHIJ>APRS [x]>:test\r"},
         {"ABCDEF-15>APRS [x]>:>Ready\r"}},
        {historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_TELEMETRY, telemetry),
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         "history:N0CALL-10:0:" + addr + maxInfo, "write:" + addr + maxInfo,
         "history:N0CALL-10:0:" + addr + shortInfo, "write:" + addr + shortInfo,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary),
         historyEvent("N0CALL-10", FILTER_QUERY, "N0CALL-10>APRS:?APRSP"),
         historyEvent("ABCDEF-15", FILTER_STATUS, "ABCDEF-15>APRS:>Ready"), "write:ABCDEF-15>APRS:>Ready"},
        5, 2);
    assert(logs.front() == "Serial task Init");
    assert(logs[1] == "Yaesu Packet: CallSign:N0CALL-10 RAW:" + ordinary);
}

static void informationTypes(int mode, int channel)
{
    const struct
    {
        std::string info;
        uint16_t type;
    } cases[] = {
        {">Ready", FILTER_STATUS},
        {"!4903.50N/07201.75W>Local", FILTER_POSITION},
        {"T#001,1,2,3,4,5,00000000", FILTER_TELEMETRY},
        {"?APRSP", FILTER_QUERY},
        {"}W1AW>APRS:>Ready", FILTER_THIRDPARTY | FILTER_STATUS},
        {":K1ABC-1  :Meet later", FILTER_MESSAGE},
        {">Readable " + std::string(124, 'P'), FILTER_STATUS},
        {">OK", FILTER_STATUS},
        {":TN0XYZ-1 :EQNS.0,1,0,0,1,0,0,1,0,0,1,0,0,1,0", FILTER_TELEMETRY},
        {"T#002,5,3,12,40,50,10000000", FILTER_TELEMETRY},
        {"!4903.50N/07201.75W_", FILTER_POSITION | FILTER_WX},
        {"_10090556c220s004g005t077r000p000P000h50b09900", FILTER_WX},
        {";HOME     *201208z4903.50N/07201.75W>", FILTER_OBJECT},
        {";RADIO    *201208z4903.50N/07201.75W>", FILTER_OBJECT},
        {";HOME     *201209z4903.50N/07201.75W>Updated", FILTER_OBJECT},
        {")HOME!4903.50N/07201.75W>", FILTER_ITEM},
        {"x", 0},
        {"!4903.50N/07201.75W" + std::string("\0_grtP", 6), FILTER_POSITION},
        {"}W1AW>APRS" + std::string("\0:>Ready", 8), FILTER_THIRDPARTY},
        {std::string("\0>Ready", 7), 0},
    };
    for (const char *call : {"N0CALL", "TN0XYZ-1"})
    {
        const std::string header = std::string(call) + ">APRS";
        const std::string inputHeader = header + (mode == 3 ? " [rx] >:" : ":");
        std::vector<Step> input;
        std::vector<std::string> expected;
        unsigned sent = 0, filtered = 0;
        for (const auto &test : cases)
        {
            const std::string raw = header + ":" + test.info.c_str();
            input.push_back({inputHeader + test.info + "\r"});
            // A NUL at the start leaves a header without information.
            if (!test.info.c_str()[0])
                continue;
            expected.push_back(historyEvent(call, test.type, raw));
            if (test.type == FILTER_QUERY || test.info.find('\0') != std::string::npos)
            {
                ++filtered;
                continue;
            }
            expected.push_back("write:" + raw);
            ++sent;
        }
        runTnc(mode, channel, input, expected, sent, filtered);
    }
}

// Only a line with a TNC2 header, SOURCE>DESTINATION:information, is a packet.
static void invalidHeaders(int channel)
{
    const std::string lines[] = {
        "ABC", "TN0XYZ>APRS", "TN0XYZ>APRS:", "TN0XYZ>:>Ready", ">APRS:>Ready",
        "TN0XYZ:>Ready", "TN0XYZ:>Ready>", "AB>APRS:>Ready", "ABCDEFGHIJ>APRS:>Ready",
        "TN0 XYZ>APRS:>Ready", "\nAT+SEND:hello",
        // The consumers read a C string, so the header must be whole before the first NUL.
        "TN0XYZ>APRS" + std::string("\0:>Ready", 8),
        "TN0XYZ>APRS:" + std::string("\0>Ready", 7),
    };
    for (const auto &line : lines)
        run(2, channel, {{line + "\r"}, {""}}, {}, 0);
    // The same for the two lines of a Yaesu record.
    for (const char *header : {"No call here", "TN0XYZ-1 APRS", "TN0XYZ-1>", "ABCDEFGHIJ>APRS",
                               ">APRS,WIDE1-1"})
        run(3, channel, {{std::string(header) + " [x]>:\r>Ready\r"}, {""}}, {}, 0);
}

// The stamp of a Yaesu record is the " [" after SOURCE>DESTINATION[,PATH].
static void yaesuStamps(int channel)
{
    for (const char *call : {"HS1AB", "ABC"})
        for (const char *path : {"APRS", "X", "APRS,WIDE1-1"})
        {
            const std::string header = std::string(call) + ">" + path;
            const std::string raw = header + ":>Ready";
            const std::vector<std::string> expected = {
                historyEvent(call, FILTER_STATUS, raw), "write:" + raw};
            run(3, channel, {{header + " [01/01 00:00:00] <UI>:\r\n>Ready\r\n"}, {""}}, expected, 1);
            run(3, channel, {{header + " [x] >:>Ready\r"}}, expected, 1);
        }
    // Brackets in the information are not a stamp.
    for (const char *record : {"N0CALL>APRS:>status [x]>:tail", "HS1AB>APRS:>a [x]>:b"})
        run(3, channel, {{std::string(record) + "\r"}, {""}}, {}, 0);
    for (const std::string info : {">see [x]>:", ">see this one [x]>:"})
    {
        const std::string raw = "HS1AB>APRS:" + info;
        run(3, channel, {{"HS1AB>APRS [x]>:\r" + info + "\r"}, {""}},
            {historyEvent("HS1AB", FILTER_STATUS, raw), "write:" + raw}, 1);
    }
}

// A line exists only when its terminator has come.
static void cutLines(int channel)
{
    for (int mode : {2, 3})
    {
        const std::string cut = mode == 2 ? "N0CALL>APRS:>cut" : "N0CALL>APRS [x]>:cut";
        run(mode, channel, {{cut}, {""}, {""}}, {}, 0);
    }
    const std::string first = "N0CALL>APRS:>one";
    const std::string second = "N0CALL-10>APRS:>two";
    const std::vector<std::string> both = {
        historyEvent("N0CALL", FILTER_STATUS, first), "write:" + first,
        historyEvent("N0CALL-10", FILTER_STATUS, second), "write:" + second};
    // CR, CRLF and LF only, in one burst and with the LF in the next pass.
    for (const char *end : {"\r", "\r\n", "\n", "\r\r\n\n"})
        run(2, channel, {{first + end + second + end}, {""}, {""}}, both, 2);
    run(2, channel, {{first + "\r"}, {"\n" + second + "\r"}, {"\n"}, {""}}, both, 2);
}

// The bytes of one line may arrive over any number of passes.
static void splitLines(int channel)
{
    const std::string raw = "N0CALL-10>APRS,WIDE1-1:>Ready";
    const std::string stamp = "N0CALL-10>APRS,WIDE1-1 [01/01 00:00:00] <UI>:";
    const std::vector<std::string> expected = {
        historyEvent("N0CALL-10", FILTER_STATUS, raw), "write:" + raw};
    for (const std::string end : {"\r", "\r\n", "\n", "\n\n"})
        for (int mode : {2, 3})
        {
            // Yaesu puts the information on the line after its header.
            const std::string wire = (mode == 2 ? raw : stamp + end + ">Ready") + end;
            for (size_t at = 1; at < wire.size(); ++at)
                run(mode, channel, {{wire.substr(0, at)}, {wire.substr(at)}, {""}}, expected, 1);
        }
    // A header without information gives way to the next one.
    run(3, channel, {{"N1CALL>APRS,WIDE1-1 [x] <UI>:\r\n\r\n" + stamp + "\r\n>Ready\r\n"}, {""}}, expected, 1);
}

static void droppedLines(int channel)
{
    const std::string next = "N0CALL>APRS:>next";
    const std::vector<std::string> expected = {
        historyEvent("N0CALL", FILTER_STATUS, next), "write:" + next};
    const std::string tooLong = "N0CALL>APRS:" + std::string(fw::tnc::LineAssembler::kCapacity, 'x');

    // Longer than the buffer: dropped whole, and its tail is no line.
    run(2, channel, {{tooLong + "Q>R:tail\r" + next + "\r"}}, expected, 1);
    run(2, channel, {{tooLong}, {"Q>R:tail\r"}, {next + "\r"}}, expected, 1);
    // The information of a Yaesu record takes its header with it.
    const std::string nextYaesu = "N0CALL>APRS [x]>:>next\r";
    run(3, channel, {{"N1CALL>APRS,WIDE1-1 [x]>:\r" + tooLong + "\r" + nextYaesu}}, expected, 1);

    // Silence ends the wait for a terminator. A shorter pause does not.
    for (int mode : {2, 3})
    {
        const std::string cut = mode == 2 ? "N1CALL>APRS:>cut" : "N1CALL>APRS,WIDE1-1 [x]>:\r";
        Step silence{""};
        silence.before = +[] { mockTime += fw::tnc::LineAssembler::kSilenceMs; };
        run(mode, channel, {{cut}, silence, {(mode == 2 ? next + "\r" : nextYaesu)}}, expected, 1);
    }
    Step pause{""};
    pause.before = +[] { mockTime += fw::tnc::LineAssembler::kSilenceMs - 100; };
    run(2, channel, {{next.substr(0, 9)}, pause, {next.substr(9) + "\r"}}, expected, 1);
    // Bytes that waited while the task was busy belong to the line.
    Step late{next.substr(9) + "\r"};
    late.before = +[] { mockTime += 10 * fw::tnc::LineAssembler::kSilenceMs; };
    run(2, channel, {{next.substr(0, 9)}, late}, expected, 1);
}

static void boundedPass(int channel)
{
    const std::string first = "N0CALL>APRS:>one";
    const std::string second = "N0CALL>APRS:>two";
    const std::vector<std::string> one = {
        historyEvent("N0CALL", FILTER_STATUS, first), "write:" + first};

    // One line per pass.
    run(2, channel, {{first + "\r" + second + "\r"}}, one, 1);
    assert(inputPort->input == second + "\r");
    // And a limit on the bytes of a port that never ends a line.
    run(2, channel, {{std::string(1500, 'x') + "\r" + first + "\r"}}, {}, 0);
    assert(inputPort->input.size() == 1500 + first.size() + 2 - 1024);
    run(2, channel, {{std::string(1500, 'x') + "\r" + first + "\r"}, {""}}, one, 1);
}

// The start of a line does not survive a change of port, mode or permission.
static void abandonedLines()
{
    const std::string next = "N0CALL>APRS:>next";
    const std::vector<std::string> expected = {
        historyEvent("N0CALL", FILTER_STATUS, next), "write:" + next};
    const std::string cut = "N1CALL>APRS:>cut";

    Step port{""};
    port.before = +[] {
        config.ext_tnc_channel = 2;
        Serial1.input = "N0CALL>APRS:>next\r";
    };
    run(2, 1, {{cut}, port}, expected, 1);

    Step mode{"N0CALL>APRS [x]>:>next\r"};
    mode.before = +[] { config.ext_tnc_mode = 3; };
    run(2, 1, {{cut}, mode}, expected, 1);

    Step denied{""};
    denied.before = +[] { portStatus[static_cast<int>(SerialEndpoint::Uart0)] = SerialStatus::Conflict; };
    Step again{next + "\r"};
    again.before = +[] { portStatus[static_cast<int>(SerialEndpoint::Uart0)] = SerialStatus::Ready; };
    run(2, 1, {{cut}, denied, again}, expected, 1);

    // A new task starts with an empty line.
    run(2, 1, {{cut}}, {}, 0);
    run(2, 1, {{next + "\r"}}, expected, 1);
}

static void lineLimits()
{
    using fw::tnc::LineAssembler;
    LineAssembler line;
    for (size_t size : {LineAssembler::kCapacity, LineAssembler::kCapacity + 1})
    {
        for (size_t i = 0; i < size; ++i)
            assert(!line.feed('x', 0, false));
        assert(line.feed('\r', 0, false) == (size == LineAssembler::kCapacity));
    }
    // The clock may wrap inside a line.
    const uint32_t start = UINT32_MAX - 10;
    line.reset();
    line.feed('a', start, false);
    line.idle(start + LineAssembler::kSilenceMs - 1);
    assert(line.feed('\r', start + LineAssembler::kSilenceMs - 1, false) && line.size() == 1);
    line.feed('a', start, false);
    line.idle(start + LineAssembler::kSilenceMs);
    assert(!line.feed('\r', start + LineAssembler::kSilenceMs, false));
}

static void checkOutput(int channel, const std::string &expected)
{
    for (int i = 1; i <= 4; ++i)
    {
        auto *port = portFor(i);
        if (port)
            assert(port->output == (port == portFor(channel) ? expected : ""));
    }
}

static void powerDiagnostic(int channel)
{
    const std::string query = "AT+POWERFSM?";
    const std::string response = "POWERFSM state=Awake event=Init reason=None outcome=Unchanged since_ms=0 retry=0";
    for (bool enabled : {false, true})
    {
        for (const auto &line : {query + "\n", " \t" + query + "\r\n", query + "\r"})
        {
            run(0, channel, {{line}}, {}, 0, true, channel, enabled);
            checkOutput(channel, response + "\r\n");
            assert(decodedBodies.empty());
            assert(settingsReads == 1 && snapshotReads == 1);
            assert(inputPort->writes == 1);
            for (const auto &log : logs)
                assert(log.find(response) == std::string::npos);
        }
    }

    for (const auto &bad : {query + "X", query.substr(0, query.size() - 1),
                           std::string("at+powerfsm?"), std::string("AT+POWERFSM=1")})
    {
        run(0, channel, {{bad + "\n"}}, {"AT:" + std::string(bad.c_str())}, 0, true);
        checkOutput(channel, "OK\r\n");
        assert(settingsReads == 0 && snapshotReads == 0);
        assert(inputPort->writes == 1);
    }

    // Only a complete, uncut command can reach either handler.
    run(0, channel, {{query}}, {}, 0, true);
    checkOutput(channel, "");
    for (const auto &bad : {query + std::string("\0x", 2), query + std::string("\0", 1),
                           std::string("AT+POWER\0FSM?", 13)})
    {
        run(0, channel, {{bad + "\n"}}, {}, 0, true);
        checkOutput(channel, "");
        assert(settingsReads == 0 && snapshotReads == 0);
    }

    Step longest{query + "\n"};
    longest.snapshot = {fw::power::State::SleepingB, fw::power::Event::WorkerStartResult,
                        fw::power::Reason::InvalidTransition, fw::fsm::Outcome::Unchanged,
                        UINT32_MAX, UINT16_MAX};
    const std::string longestLine = "POWERFSM state=SleepingB event=WorkerStartResult reason=InvalidTransition "
                                    "outcome=Unchanged since_ms=4294967295 retry=65535";
    run(0, channel, {longest, {query + "\n"}}, {}, 0, true);
    checkOutput(channel, longestLine + "\r\n" + response + "\r\n");
    assert(snapshotReads == 2 && inputPort->writes == 2); // One for each of two replies.

    run(0, channel, {{query + "\n"}}, {}, 0);
    assert(inputPort->input == query + "\n");
    checkOutput(channel, "");

    for (int atChannel = 1; atChannel <= 4; ++atChannel)
    {
        if (!portFor(atChannel))
            continue;
        const std::string packet = "N0CALL>APRS:>Ready";
        if (portFor(atChannel) == portFor(channel))
        {
            for (int mode : {1, 3})
            {
                run(mode, channel, {{query + "\r"}}, {}, 0, false, atChannel);
                checkOutput(channel, "");
                assert(inputPort->input.empty());
                if (mode == 1)
                    assert(inputPort->consumed == query + "\r");
            }
            run(2, channel, {{query + "\r"}}, {"AT:" + query}, 0, false, atChannel);
            assert(!snapshotReads);
            checkOutput(channel, "OK\r\n");
            run(2, channel, {{packet + "\r" + query + "\n"}},
                {historyEvent("N0CALL", FILTER_STATUS, packet), "write:" + packet, "AT:" + query},
                1, false, atChannel);
            checkOutput(channel, "OK\r\n");
        }
        else
        {
            run(2, channel, {{packet + "\r", true, 0, true, query + "\n"}},
                {historyEvent("N0CALL", FILTER_STATUS, packet), "write:" + packet},
                1, false, atChannel);
            checkOutput(atChannel, response + "\r\n");
            assert(portFor(atChannel)->writes == 1);
        }
    }
}

// A reply and its CRLF leave in one write(), since USB Serial/JTAG loses lines that take two.
static void atReplies(int channel)
{
    const std::string longReply(atReplyLimit, 'r');
    for (const std::string command : {"AT+TEST", "AT+LONG"})
    {
        run(0, channel, {{command + "\n"}}, {"AT:" + command}, 0, true);
        checkOutput(channel, (command == "AT+LONG" ? longReply : std::string("OK")) + "\r\n");
        assert(inputPort->writes == 1);
    }

    // A write that no host takes in time comes back short: end the line and do not retry.
    static size_t limit;
    for (size_t taken : {size_t{256}, size_t{0}})
    {
        limit = taken;
        Step step{"AT+LONG\n"};
        step.before = +[] {
            for (MockSerial *port : {&Serial0, &Serial1, &Serial})
                port->writeLimit = limit;
#if SOC_UART_HP_NUM > 2 || (SOC_UART_NUM > 2 && ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 3, 6))
            Serial2.writeLimit = limit;
#endif
        };
        run(0, channel, {step, {""}}, {"AT:AT+LONG"}, 0, true);
        checkOutput(channel, longReply.substr(0, taken) + std::string("\r\n").substr(0, taken));
        assert(inputPort->writes == 2);
    }
}

static void boundedAt()
{
    const std::string full = "AT+" + std::string(509, 'x');
    run(0, 1, {{full.substr(0, 500)}, {full.substr(500) + "\r\nAT\n"}, {""}},
        {"AT:" + full, "AT:AT"}, 0, true);
    checkOutput(1, "OK\r\nOK\r\n");
    run(0, 1, {{full + "x\nAT+NEXT\r"}}, {"AT:AT+NEXT"}, 0, true);
    run(0, 1, {{"AT+TEST"}}, {}, 0, true);
    run(0, 1, {{"AT+NEW\n"}}, {"AT:AT+NEW"}, 0, true);

    const std::string noise(16384, 'x');
    run(0, 1, {{noise}}, {}, 0, true);
    assert(inputPort->consumed.size() == 1024);
    std::vector<Step> burst(17);
    burst[0].input = noise + "AT+TAIL\nAT+NEW\n";
    run(0, 1, burst, {"AT:AT+NEW"}, 0, true);
    assert(inputPort->input.empty());

    // Interrupted and slow lines both discard their suffix up to the next delimiter.
    Step gap{"AT+TAIL\rAT+NEW\n"};
    gap.before = +[] { mockTime += 1000; };
    run(0, 1, {{"AT+"}, gap}, {"AT:AT+NEW"}, 0, true);
    Step slow{"x"};
    slow.before = +[] { mockTime += 850; };
    Step end = slow;
    end.input = "AT+TAIL\nAT+NEW\r";
    run(0, 1, {{"AT+"}, slow, slow, slow, slow, slow, end}, {"AT:AT+NEW"}, 0, true);
    mockTime = UINT32_MAX - 10;
    Step across{"TEST\n"};
    across.before = +[] { mockTime += 25; };
    run(0, 1, {{"AT+"}, across}, {"AT:AT+TEST"}, 0, true);

    // A cut line is forgotten after five quiet seconds, so that a stray byte
    // does not take a command that comes much later.
    Step quiet{""};
    quiet.before = +[] { mockTime += 5000; };
    for (const std::string stray : {std::string("x"), std::string(1, '\0')})
        run(0, 1, {{stray}, quiet, {"AT+NEW\n"}}, {"AT:AT+NEW"}, 0, true);
    Step soon{"AT+TAIL\nAT+NEW\n"};
    soon.before = +[] { mockTime += 4999; };
    run(0, 1, {{"x"}, soon}, {"AT:AT+NEW"}, 0, true);

    Step moved{""};
    moved.before = +[] {
        config.at_cmd_uart = 2;
        Serial1.input = "AT+NEW\n";
    };
    run(0, 1, {{"AT+OLD"}, moved}, {"AT:AT+NEW"}, 0, true);
    checkOutput(2, "OK\r\n");
    run(0, 1, {{"AT+OLD\n", true, 0, true, "", true, +[] { config.at_cmd_uart = 2; }}}, {}, 0, true);
    checkOutput(1, "");
}

static void sharedTerminal()
{
    const std::string a = "N0CALL>APRS:>first", b = "AT1ABC>APRS:>second ";
    const std::string first = historyEvent("N0CALL", FILTER_STATUS, a);
    const std::string second = historyEvent("AT1ABC", FILTER_STATUS, b);
    const std::vector<std::string> both{first, "write:" + a, second, "write:" + b};
    for (int channel = 1; channel <= 4; ++channel)
    {
        if (!portFor(channel))
            continue;
        for (int atChannel = 1; atChannel <= 4; ++atChannel)
        {
            if (portFor(channel) != portFor(atChannel))
                continue;
            run(2, channel, {{a + "\r" + b + "\r"}, {""}}, both, 2, false, atChannel);
            checkOutput(channel, "");
            run(2, channel, {{a + "\r\n AT+"}, {"TEST \r\n" + b + "\n"}, {""}},
                {first, "write:" + a, "AT:AT+TEST", second, "write:" + b}, 2, false, atChannel);
            checkOutput(channel, "OK\r\n");
            run(2, channel, {{"AT\n" + a + "\r"}, {""}},
                {"AT:AT", first, "write:" + a}, 1, false, atChannel);
            run(2, channel, {{std::string(1024, 'x') + "AT+TAIL\n" + a + "\n"}, {""}},
                {first, "write:" + a}, 1, false, atChannel);
        }
    }

    // Noisy AT on another physical port must leave a turn for each packet.
    run(2, 2, {{a + "\r" + b + "\r", true, 0, true, std::string(4096, 'x')}, {""}},
        both, 2, false, 1);
    assert(Serial0.consumed.size() == 2048);
    // No second reader on binary or two-line Yaesu streams.
    run(1, 1, {{std::string(1024, 'x') + "AT+TEST\n"}}, {}, 0, false, 1);
    assert(inputPort->input == "AT+TEST\n");
    run(3, 1, {{"N0CALL>APRS [x]>:\rAT+TEST\r"}}, {
        historyEvent("N0CALL", pkgType("AT+TEST", 7), "N0CALL>APRS:AT+TEST"),
        "write:N0CALL>APRS:AT+TEST"}, 1, false, 1);
}

static void revalidateDiagnostic()
{
    const std::string query = "AT+POWERFSM?\n";
    const std::string response = "POWERFSM state=Awake event=Init reason=None outcome=Unchanged since_ms=0 retry=0\r\n";

    // Failed try-read, disabled AT, and physical port reassignment all
    // consume the already-read query without replying or invoking AT.
    for (const Step &step : {
            Step{query, true, 0, true, "", false},
            Step{query, true, 0, true, "", true, +[] { config.at_cmd_uart = 0; }},
            Step{query, true, 0, true, "", true, +[] { config.at_cmd_uart = 2; }},
            Step{query, true, 0, true, "", true, +[] { config.at_cmd_uart = 255; }}})
    {
        run(0, 1, {step}, {}, 0, true);
        checkOutput(1, "");
        assert(settingsReads == 1 && snapshotReads == 0);
        assert(logs.size() == 1 && logs.front() == "Serial task Init");
    }

    // An alias reassignment is the same physical port only with CDC disabled.
    for (int channel : {1, 4})
    {
        run(0, channel, {{query, true, 0, true, "", true, +[] {
                config.at_cmd_uart = config.at_cmd_uart == 1 ? 4 : 1;
            }}}, {}, 0, true);
#if ARDUINO_USB_CDC_ON_BOOT
        checkOutput(channel, "");
        assert(settingsReads == 1 && snapshotReads == 0);
#else
        checkOutput(channel, response);
        assert(settingsReads == 1 && snapshotReads == 1);
#endif
    }

    // A TNC port that becomes shared during the read retains legacy AT
    // handling. It cannot expose the local status on that shared transport.
    run(0, 1, {{query, true, 0, true, "", true, +[] {
            config.ext_tnc_enable = true;
            config.ext_tnc_mode = 2;
            config.ext_tnc_channel = 1;
        }}}, {"AT:AT+POWERFSM?"}, 0, true);
    checkOutput(1, "OK\r\n");
    assert(settingsReads == 1 && snapshotReads == 0);

    for (int channel : {1, 4})
    {
        const Step tncAlias{query, true, 0, true, "", true, +[] {
                config.ext_tnc_enable = true;
                config.ext_tnc_mode = 2;
                config.ext_tnc_channel = config.at_cmd_uart == 1 ? 4 : 1;
            }};
#if ARDUINO_USB_CDC_ON_BOOT
        run(0, channel, {tncAlias}, {}, 0, true);
        checkOutput(channel, response);
        assert(settingsReads == 1 && snapshotReads == 1);
#else
        run(0, channel, {tncAlias}, {"AT:AT+POWERFSM?"}, 0, true);
        checkOutput(channel, "OK\r\n");
        assert(settingsReads == 1 && snapshotReads == 0);
#endif
    }

    // A normal command preserves existing AT routing without settings reads.
    run(0, 1, {{"AT+TEST\n", true, 0, true, "", false}},
        {"AT:AT+TEST"}, 0, true);
    checkOutput(1, "OK\r\n");
    assert(settingsReads == 0 && snapshotReads == 0);
}

static void permissionDenial()
{
    for (auto denied : {SerialStatus::Disabled, SerialStatus::Unsupported, SerialStatus::Conflict,
                        SerialStatus::PendingReboot, SerialStatus::NotReady, SerialStatus::InvalidProfile,
                        SerialStatus::DirectionUnavailable})
    {
        Step denyTnc{"N0CALL>APRS:>Ready\r"};
        Step denyAt{"AT+TEST\n"};
        static SerialStatus deniedStatus;
        deniedStatus = denied;
        denyTnc.before = denyAt.before = +[] {
            portStatus[static_cast<int>(SerialEndpoint::Uart0)] = deniedStatus;
        };
        run(2, 1, {denyTnc}, {}, 0);
        assert(inputPort->input == denyTnc.input);
        run(0, 1, {denyAt}, {}, 0, true);
        assert(inputPort->input == denyAt.input);
        checkOutput(1, "");
    }

    // The special query checks both freshness and owner permission again.
    run(0, 1, {{"AT+POWERFSM?\n", true, 0, true, "", true, +[] {
        portStatus[static_cast<int>(SerialEndpoint::Uart0)] = SerialStatus::PendingReboot;
    }}}, {}, 0, true);
    checkOutput(1, "");
    assert(settingsReads == 1 && snapshotReads == 0);

    // Ordinary AT replies follow the original stream when the command edits settings.
    run(0, 1, {{"AT+SWITCH\n"}}, {"AT:AT+SWITCH"}, 0, true, 1);
    checkOutput(1, "OK\r\n");

    Step disableTnc{"AT+TEST\n"};
    disableTnc.before = +[] { config.ext_tnc_enable = false; };
    run(1, 1, {disableTnc}, {"AT:AT+TEST"}, 0, true, 1);
    checkOutput(1, "OK\r\n");
    run(4, 1, {{"AT+POWERFSM?\n"}}, {"AT:AT+POWERFSM?"}, 0, true, 1);
    checkOutput(1, "OK\r\n");
}

static void partialKiss()
{
    KissParser parser;
    // The decoder stub observes the parser boundary independently of AX.25.
    decodedBodies.clear();
    for (size_t extra : {0u, 1u, 20u})
    {
        parser.feed(FEND);
        parser.feed(CMD_DATA);
        for (size_t i = 0; i < AX25_MAX_FRAME_LEN + extra; ++i)
            parser.feed('A');
        parser.feed(FEND);
    }
    assert(decodedBodies == std::vector<std::string>{std::string(AX25_MAX_FRAME_LEN, 'A')});
    decodedBodies.clear();
    parser.preambleMs = 123;
    parser.tailMs = 456;
    parser.slotTimeMs = 789;
    parser.persistence = 42;
    parser.feed(FEND);
    parser.feed(CMD_DATA);
    parser.feed(FESC);
    parser.discardPartialFrame();
    assert(parser.preambleMs == 123 && parser.tailMs == 456 && parser.slotTimeMs == 789 && parser.persistence == 42);

    const std::string prefix("\xc0\0A\xdb", 4);
    const std::string suffix("\xdc\xc0", 2);
    const std::string fresh("\xc0\0B\xc0", 4);

    run(1, 1, {{prefix}, {suffix}}, {}, 0);
    assert(decodedBodies == std::vector<std::string>{std::string("A\xc0", 2)});
    assert(permissions == 2);

    Step switched{""};
    switched.before = +[] {
        config.ext_tnc_channel = 2;
        Serial1.input = std::string("\xdc\xc0\xc0\0B\xc0", 6);
    };
    run(1, 1, {{prefix}, switched}, {}, 0);
    assert(decodedBodies == std::vector<std::string>{"B"});
    assert(Serial1.input.empty());

    // Switching mode or losing permission discards partial KISS state, even
    // when the physical endpoint is the same when reception resumes.
    for (bool modeChange : {false, true})
    {
        Step stop{""};
        Step resume{suffix + fresh};
        if (modeChange)
        {
            stop.input = "mode 4 leaves input queued";
            stop.before = +[] { config.ext_tnc_mode = 4; };
            resume.before = +[] {
                assert(Serial0.input == "mode 4 leaves input queued");
                config.ext_tnc_mode = 1;
            };
        }
        else
        {
            stop.before = +[] { portStatus[static_cast<int>(SerialEndpoint::Uart0)] = SerialStatus::Conflict; };
            resume.before = +[] { portStatus[static_cast<int>(SerialEndpoint::Uart0)] = SerialStatus::Ready; };
        }
        run(1, 1, {{prefix}, stop, resume}, {}, 0);
        assert(decodedBodies == std::vector<std::string>{"B"});
    }

    // A channel 1/4 edit only invalidates a frame when the endpoint changes.
    Step alias{""};
    alias.before = +[] {
        config.ext_tnc_channel = 4;
        Serial.input = std::string("\xdc\xc0", 2);
    };
    run(1, 1, {{prefix}, alias}, {}, 0);
#if ARDUINO_USB_CDC_ON_BOOT
    assert(decodedBodies.empty());
#else
    assert(decodedBodies == std::vector<std::string>{std::string("A\xc0", 2)});
#endif

    // An edit in the middle of a burst does not split the burst or switch its stream.
    Step midBurst{fresh};
    midBurst.onByte = +[] { config.ext_tnc_channel = 2; Serial1.input = "queued"; };
    run(1, 1, {midBurst}, {}, 0);
    assert(decodedBodies == std::vector<std::string>{"B"});
    assert(Serial1.input == "queued" && Serial0.input.empty());
    assert(permissions == 1);

    // A fresh task must not inherit a partial frame from the previous task.
    run(1, 1, {{prefix}}, {}, 0);
    run(1, 1, {{suffix + fresh}}, {}, 0);
    assert(decodedBodies == std::vector<std::string>{"B"});
}

static void checkInitialization()
{
    config.ext_tnc_enable = true;
    config.ext_tnc_channel = 2;
    config.at_cmd_uart = 1;
#ifdef PPPOS
    config.ppp_rx_gpio = 6;
    config.ppp_tx_gpio = 7;
    config.ppp_rst_gpio = 8;
    config.ppp_serial_baudrate = 921600;
#endif
    fw::settings::publishSerialSettings();
    constexpr fw::bus::ExternalUart claim{6, 7, 8, 921600};
    initUarts(claim);
    assert(initializationCalls == 1 && initialPins == (uint64_t{1} << 42));
    assert(initialWiring.rx == 6 && initialWiring.tx == 7 && initialWiring.aux == 8 && initialWiring.baud == 921600);
    for (int channel = 1; channel <= 4; ++channel)
    {
        run(4, channel, {{""}}, {}, 0);
        assert(Serial1.getTimeout() == (channel == 2 ? 10 : 1000));
        assert(Serial.getTimeout() == (channel == 1 && ARDUINO_USB_MODE ? 10 : 1000));
        if (ARDUINO_USB_CDC_ON_BOOT)
            assert(Serial0.getTimeout() == 1000);
    }
    run(1, 2, {{""}}, {}, 0, false, -1, true, +[] {
        portStatus[static_cast<int>(SerialEndpoint::Uart1)] = SerialStatus::Conflict;
    });
    assert(Serial1.getTimeout() == 1000);
}

static void mirrorFrames()
{
    uint8_t pkg[KISS_MAX_PACKET_LEN];
    AX25Body body{};
    body.length = 3;
    body.data[0] = 0xC0;
    body.data[1] = 0xDB;
    body.data[2] = 0x00;
    const std::string kiss("\xc0\0\xdb\xdc\xdb\xdd\0\xc0", 8);
    const String text = "N0CALL>APRS:>Ready";
    for (int channel = 0; channel <= 5; ++channel)
    {
        for (int mode = 0; mode <= 5; ++mode)
        {
            for (bool enabled : {false, true})
            {
                run(0, 1, {}, {}, 0); // Clear virtual ports and permissions.
                config.ext_tnc_enable = enabled;
                config.ext_tnc_channel = channel;
                config.ext_tnc_mode = mode;
                fw::settings::publishSerialSettings();
                const auto canSend = enabled && portFor(channel) && (mode == 1 || mode == 2);
                mirrorExternalTnc(pkg, body, text, true);
                checkOutput(canSend ? channel : 0, canSend ? (mode == 1 ? kiss : "N0CALL>APRS:>Ready\r\n") : "");
            }
        }
    }
    run(0, 1, {}, {}, 0);
    config.ext_tnc_enable = true;
    config.ext_tnc_channel = 1;
    config.ext_tnc_mode = 1;
    fw::settings::publishSerialSettings();
    // An unpublished writer edit does not change the frame destination.
    config.ext_tnc_channel = 2;
    config.ext_tnc_mode = 2;
    settingsAvailable = false;
    mirrorExternalTnc(pkg, body, text, false);
    checkOutput(1, kiss);
    assert(settingsReads == 0 && permissions == 1);
    Serial0.output.clear();
    fw::settings::publishSerialSettings();
    mirrorExternalTnc(pkg, body, text, false);
    checkOutput(0, "");
    assert(permissions == 1);
    portStatus[static_cast<int>(SerialEndpoint::Uart1)] = SerialStatus::PendingReboot;
    mirrorExternalTnc(pkg, body, text, true);
    checkOutput(0, "");
    assert(permissions == 2);
    portStatus[static_cast<int>(SerialEndpoint::Uart1)] = SerialStatus::Ready;
    onWriteBytes = +[] {
        config.ext_tnc_channel = 4;
        config.ext_tnc_mode = 1;
        fw::settings::publishSerialSettings();
    };
    mirrorExternalTnc(pkg, body, text, true);
    checkOutput(2, "N0CALL>APRS:>Ready\r\n");
    assert(permissions == 3);
    Serial1.output.clear();
    const auto alias = fw::bus::resolveSerialRoute(SerialRole::Tnc, 4, fw::bus::kSerialTarget);
    portStatus[static_cast<int>(alias)] = SerialStatus::Conflict;
    std::memset(pkg, 0xA5, sizeof(pkg));
    mirrorExternalTnc(pkg, body, text, true);
    checkOutput(0, "");
    for (auto byte : pkg)
        assert(byte == 0xA5); // No KISS encoding before permission.
    portStatus[static_cast<int>(alias)] = SerialStatus::Ready;
    body.length = AX25_MAX_FRAME_LEN;
    std::memset(body.data, FESC, body.length);
    mirrorExternalTnc(pkg, body, text, false);
    std::string maxFrame("\xc0\0", 2);
    for (unsigned i = 0; i < AX25_MAX_FRAME_LEN; ++i)
        maxFrame += std::string("\xdb\xdd", 2);
    maxFrame += static_cast<char>(FEND);
    checkOutput(4, maxFrame);
    assert(maxFrame.size() == KISS_MAX_PACKET_LEN);
    settingsAvailable = true;
}

int main()
{
    permissionDenial();
    partialKiss();
    checkInitialization();
    mirrorFrames();
    for (int channel = 1; channel <= 4; ++channel)
    {
        if (!portFor(channel))
        {
            run(2, channel, {{"N0CALL>APRS:hello\r"}}, {}, 0);
            assert(inputPort->input == "N0CALL>APRS:hello\r");
            run(3, channel, {{"N0CALL>APRS [x]>:hello\r"}}, {}, 0);
            assert(inputPort->input == "N0CALL>APRS [x]>:hello\r");
            run(0, channel, {{"AT+POWERFSM?\n"}}, {}, 0, true);
            assert(inputPort->input == "AT+POWERFSM?\n");
            continue;
        }
        tnc2(channel);
        yaesu(channel);
        uplinkRules(2, channel);
        uplinkRules(3, channel);
        informationTypes(2, channel);
        informationTypes(3, channel);
        invalidHeaders(channel);
        yaesuStamps(channel);
        cutLines(channel);
        splitLines(channel);
        droppedLines(channel);
        boundedPass(channel);

        run(2, channel, {{"TN0XYZ>APRS:T#001,1,2,3,4,5,00000000\r"}},
            {"history:TN0XYZ:" + std::to_string(FILTER_TELEMETRY) +
                 ":TN0XYZ>APRS:T#001,1,2,3,4,5,00000000",
             "write:TN0XYZ>APRS:T#001,1,2,3,4,5,00000000"}, 1);

        uplinkActive = false;
        run(2, channel, {{"TN0XYZ>APRS:T#001,1,2,3,4,5,00000000\r"}},
            {"history:TN0XYZ:" + std::to_string(FILTER_TELEMETRY) +
                 ":TN0XYZ>APRS:T#001,1,2,3,4,5,00000000"}, 0);
        uplinkActive = true;

        const std::string frame("\xc0\0\xdb\xdc\xc0", 5);
        run(1, channel, {{frame}}, {}, 0);
        assert(inputPort->consumed == frame);
        assert(decodedBodies == std::vector<std::string>{std::string("\xc0", 1)});

        run(0, channel, {{"  AT+TEST  \n"}}, {"AT:AT+TEST"}, 0, true);
        assert(inputPort->output == "OK\r\n");
        for (int mode : {0, 4, 5})
        {
            run(mode, channel, {{"N0CALL>APRS:>Ready\r"}}, {}, 0);
            assert(inputPort->input == "N0CALL>APRS:>Ready\r");
            assert(decodedBodies.empty());
        }
    }
    for (int channel = 1; channel <= 4; ++channel)
        if (portFor(channel))
        {
            atReplies(channel);
            powerDiagnostic(channel);
        }
    boundedAt();
    sharedTerminal();
    revalidateDiagnostic();
    abandonedLines();
    lineLimits();
    std::printf("Serial task known answers passed with %d UARTs (%d HP), CDC=%d, MODE=%d\n",
                SOC_UART_NUM, SOC_UART_HP_NUM, ARDUINO_USB_CDC_ON_BOOT, ARDUINO_USB_MODE);
}
