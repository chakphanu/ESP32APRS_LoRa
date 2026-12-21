#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include <Arduino.h>
#include <KISS.h>
#include "app/power_status.h"
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "commands/serial.h"
#include "main.h"
#include "network/aprs_is.h"
#include "stdlib_noniso.h"
#include "config_persistence.h"

MockSerial Serial0, Serial1;
#if ARDUINO_USB_CDC_ON_BOOT
MockSerial Serial;
#endif
#if SOC_UART_NUM > 2
MockSerial Serial2;
#endif

Configuration config{};
statusType status{};
unsigned long timerSerial;
int nmea_idx;
bool settingsHeld = false;
void (*onLineEnd)() = nullptr;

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
};

struct StopTask {};
const std::vector<Step> *steps;
MockSerial *inputPort;
size_t iteration;
MockSerial *atPort;
std::vector<std::string> events;
std::vector<std::string> logs;
std::string kissBytes;
bool settingsAvailable = true;
unsigned settingsReads;
unsigned snapshotReads;

MockSerial *portFor(int channel)
{
    switch (channel)
    {
    case 1: return &Serial0;
    case 2: return &Serial1;
#if SOC_UART_NUM > 2
    case 3: return &Serial2;
#endif
    case 4: return &Serial;
    default: return nullptr;
    }
}

void run(int mode, int channel, const std::vector<Step> &input,
         const std::vector<std::string> &expected, unsigned sent,
         bool at = false, int atChannel = -1, bool extEnabled = true)
{
    config.ext_tnc_enable = (!at || atChannel >= 0) && extEnabled;
    config.ext_tnc_mode = mode;
    config.ext_tnc_channel = channel;
    config.at_cmd_uart = atChannel >= 0 ? atChannel : (at ? channel : 0);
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
            port->bulkWrites = 0;
        }

    steps = &input;
    iteration = 0;
    events.clear();
    logs.clear();
    kissBytes.clear();
    settingsReads = snapshotReads = 0;
    onLineEnd = nullptr;
    assert(!settingsHeld);
    status.rf2inet = 7;
    nmea_idx = 123;
    try
    {
        taskSerial(nullptr);
        assert(false);
    }
    catch (const StopTask &)
    {
    }

    assert(nmea_idx == 0);
    assert(status.rf2inet == 7 + sent);
    if (events != expected)
    {
        std::fprintf(stderr, "mode %d channel %d mismatch\n", mode, channel);
        for (const auto &event : events)
            std::fprintf(stderr, "actual: %s\n", event.c_str());
        for (const auto &event : expected)
            std::fprintf(stderr, "expected: %s\n", event.c_str());
        assert(events == expected);
    }
}
}

unsigned long millis()
{
    static unsigned long time = 0;
    return ++time;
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
    settingsAvailable = step.settingsAvailable;
    currentSnapshot = step.snapshot;
    onLineEnd = step.onRead;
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

int pkgListUpdate(const char *call, const char *raw, uint16_t type, bool channel,
                  const rfRxInfoType *rf)
{
    assert(channel && rf == nullptr);
    // History owns its copy of the arguments.
    events.push_back("history:" + std::string(call) + ":" + std::to_string(type) + ":" + raw);
    return (*steps)[iteration - 1].historyResult;
}

bool aprsWriteLine(const char *text)
{
    events.push_back("write:" + std::string(text));
    return (*steps)[iteration - 1].writeResult;
}

// Keep the explicit-length overload distinguishable from the C-string API.
bool aprsWriteLine(const char *data, size_t len)
{
    events.push_back("write-length:" + std::string(data, len));
    return (*steps)[iteration - 1].writeResult;
}

void KissParser::feed(uint8_t byte)
{
    kissBytes += static_cast<char>(byte);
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

String handleATCommand(String cmd)
{
    assert(!settingsHeld);
    events.push_back("AT:" + std::string(cmd.c_str()));
    return "OK";
}

static std::string historyEvent(const char *call, uint16_t type, const std::string &raw)
{
    return "history:" + std::string(call) + ":" + std::to_string(type) + ":" + raw;
}

static void tnc2(int channel)
{
    const std::string addr = "N0CALL-10>APRS,WIDE1-1:";
    const std::string ordinary = addr + ">Ready";
    const std::string telemetry = "N0CALL>APRS:T#001,1,2,3,4,5,00000000";
    const std::string query = addr + "?APRSP";
    const std::string maxLine = addr + std::string(299 - addr.size(), 'x');
    const std::string tooLong = maxLine + "x";
    const std::string shortLine = "A>B:c";
    const std::string nulLine = ordinary + std::string("\0ignored", 8);

    run(2, channel,
        {{ordinary + "\r"}, {telemetry + "\r", false},
         {ordinary + "\r", true, -1}, {ordinary + "\r", true, 0, false},
         {maxLine + "\r"}, {shortLine + "\r"}, {tooLong + "\r"},
         {nulLine + "\r"}, {ordinary + std::string(300 - ordinary.size(), '\0') + "\r"},
         {query + "\r"}, {""}, {"ABCDEFGHIJ>APRS:too-long-call\r"},
         {"\r"}, {"ABC\r"}},
        {historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL", FILTER_TELEMETRY, telemetry),
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         "history:N0CALL-10:0:" + maxLine, "write:" + maxLine,
         "history:A:0:" + shortLine, "write:" + shortLine,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_QUERY, query), "write:" + query,
         "history:ABC:0:ABC", "write:ABC"},
        7);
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

    run(3, channel,
        {{header + ">Ready\r"}, {header + "T#001,1,2,3,4,5,00000000\r", false},
         {header + ">Ready\r", true, -1}, {header + ">Ready\r", true, 0, false},
         {header + maxInfo + "\r"}, {header + shortInfo + "\r"},
         {header + tooLong + "\r"},
         {header + ">Ready" + std::string("\0ignored", 8) + "\r"},
         {""}, {"ABCDEFGHIJK>APRS [x]>:ignored\r"}, {"No packet\r"},
         {"N0CALL-10>APRS [x]>:?APRSP\r"}, {"ABCDEFGHIJ>APRS [x]>:test\r"}},
        {historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_TELEMETRY, telemetry),
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         "history:N0CALL-10:0:" + addr + maxInfo, "write:" + addr + maxInfo,
         "history:N0CALL-10:0:" + addr + shortInfo, "write:" + addr + shortInfo,
         historyEvent("N0CALL-10", FILTER_STATUS, ordinary), "write:" + ordinary,
         historyEvent("N0CALL-10", FILTER_QUERY, "N0CALL-10>APRS:?APRSP"), "write:N0CALL-10>APRS:?APRSP",
         "history:ABCDEFGHIJ:0:ABCDEFGHIJ>APRS:test", "write:ABCDEFGHIJ>APRS:test"},
        7);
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
        for (const auto &test : cases)
        {
            const std::string raw = header + ":" + test.info.c_str();
            input.push_back({inputHeader + test.info + "\r"});
            expected.push_back(historyEvent(call, test.type, raw));
            expected.push_back("write:" + raw);
        }
        run(mode, channel, input, expected, input.size());
    }
}

static void incompleteTnc2(int channel)
{
    run(2, channel,
        {{"TN0XYZ>APRS\r"}, {"TN0XYZ>APRS:\r"}, {"TN0XYZ>:>Ready\r"},
         {"TN0XYZ>APRS" + std::string("\0:>Ready\r", 9)}},
        {historyEvent("TN0XYZ", 0, "TN0XYZ>APRS"), "write:TN0XYZ>APRS",
         historyEvent("TN0XYZ", 0, "TN0XYZ>APRS:"), "write:TN0XYZ>APRS:",
         historyEvent("TN0XYZ", 0, "TN0XYZ>:>Ready"), "write:TN0XYZ>:>Ready",
         historyEvent("TN0XYZ", 0, "TN0XYZ>APRS"), "write:TN0XYZ>APRS"}, 4);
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
        for (const auto &line : {query + "\n", " \t" + query + "\r\n", query})
        {
            run(0, channel, {{line}}, {}, 0, true, channel, enabled);
            checkOutput(channel, response + "\r\n");
            assert(kissBytes.empty());
            assert(settingsReads == 1 && snapshotReads == 1);
            assert(inputPort->bulkWrites == 1);
            for (const auto &log : logs)
                assert(log.find(response) == std::string::npos);
        }
    }

    for (const auto &bad : {query + "X", query.substr(0, query.size() - 1),
                           std::string("at+powerfsm?"), std::string("AT+POWERFSM=1"),
                           query + std::string("\0x", 2), query + std::string("\0", 1),
                           std::string("AT+POWER\0FSM?", 13)})
    {
        run(0, channel, {{bad + "\n"}}, {"AT:" + std::string(bad.c_str())}, 0, true);
        checkOutput(channel, "OK\r\n");
        assert(settingsReads == 0 && snapshotReads == 0);
        assert(inputPort->bulkWrites == 2);
    }

    Step longest{query + "\n"};
    longest.snapshot = {fw::power::State::SleepingB, fw::power::Event::WorkerStartResult,
                        fw::power::Reason::InvalidTransition, fw::fsm::Outcome::Unchanged,
                        UINT32_MAX, UINT16_MAX};
    const std::string longestLine = "POWERFSM state=SleepingB event=WorkerStartResult reason=InvalidTransition "
                                    "outcome=Unchanged since_ms=4294967295 retry=65535";
    run(0, channel, {longest, {query + "\n"}}, {}, 0, true);
    checkOutput(channel, longestLine + "\r\n" + response + "\r\n");
    assert(snapshotReads == 2 && inputPort->bulkWrites == 2);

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
            for (int mode : {1, 2, 3})
            {
                run(mode, channel, {{query + "\r"}}, {}, 0, false, atChannel);
                checkOutput(channel, "");
                assert(inputPort->input.empty());
                if (mode == 1)
                    assert(kissBytes == query + "\r");
            }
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
            assert(portFor(atChannel)->bulkWrites == 1);
        }
    }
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

int main()
{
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
        informationTypes(2, channel);
        informationTypes(3, channel);
        incompleteTnc2(channel);

        run(2, channel, {{"TN0XYZ>APRS:T#001,1,2,3,4,5,00000000\r"}},
            {"history:TN0XYZ:" + std::to_string(FILTER_TELEMETRY) +
                 ":TN0XYZ>APRS:T#001,1,2,3,4,5,00000000",
             "write:TN0XYZ>APRS:T#001,1,2,3,4,5,00000000"}, 1);

        const std::string frame("\xc0\0\xdb\xdc\xc0", 5);
        run(1, channel, {{frame}}, {}, 0);
        assert(kissBytes == frame);

        run(0, channel, {{"  AT+TEST  \n"}}, {"AT:AT+TEST"}, 0, true);
        assert(inputPort->output == "OK\r\n");
        for (int mode : {0, 4, 5})
        {
            run(mode, channel, {{"N0CALL>APRS:>Ready\r"}}, {}, 0);
            assert(inputPort->input == "N0CALL>APRS:>Ready\r");
            assert(kissBytes.empty());
        }
    }
    for (int channel = 1; channel <= 4; ++channel)
        if (portFor(channel))
            powerDiagnostic(channel);
    revalidateDiagnostic();
    std::printf("Serial task known answers passed with %d UARTs, CDC=%d, MODE=%d\n",
                SOC_UART_NUM, ARDUINO_USB_CDC_ON_BOOT, ARDUINO_USB_MODE);
}
