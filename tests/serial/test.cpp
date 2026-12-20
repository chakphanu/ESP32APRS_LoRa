#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

#include <Arduino.h>
#include <KISS.h>
#include "aprs/history.h"
#include "aprs/packet_type.h"
#include "commands/serial.h"
#include "main.h"
#include "network/aprs_is.h"
#include "stdlib_noniso.h"

MockSerial Serial0, Serial1, Serial;
#if SOC_UART_NUM > 2
MockSerial Serial2;
#endif

Configuration config{};
statusType status{};
unsigned long timerSerial;
int nmea_idx;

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
struct Step
{
    std::string input;
    bool rf2inet = true;
    int historyResult = 0;
    bool writeResult = true;
};

struct StopTask {};
const std::vector<Step> *steps;
MockSerial *inputPort;
size_t iteration;
std::vector<std::string> events;
std::vector<std::string> logs;
std::string kissBytes;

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
         bool at = false)
{
    config.ext_tnc_enable = !at;
    config.ext_tnc_mode = mode;
    config.ext_tnc_channel = channel;
    config.at_cmd_uart = at ? channel : 0;
    inputPort = portFor(channel);
    // Feed an unrelated UART if this target has no configured UART.
    if (!inputPort)
        inputPort = &Serial1;
    for (int i = 1; i <= 4; ++i)
        if (auto *port = portFor(i))
        {
            port->input.clear();
            port->output.clear();
        }

    steps = &input;
    iteration = 0;
    events.clear();
    logs.clear();
    kissBytes.clear();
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
    inputPort->input += step.input;
}

void mockLog(const char *format, ...)
{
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

String handleATCommand(String cmd)
{
    events.push_back("AT:" + std::string(cmd.c_str()));
    return "OK";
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

    // TNC2 currently passes the whole line to the classifier.
    run(2, channel,
        {{ordinary + "\r"}, {telemetry + "\r", false},
         {ordinary + "\r", true, -1}, {ordinary + "\r", true, 0, false},
         {maxLine + "\r"}, {shortLine + "\r"}, {tooLong + "\r"},
         {nulLine + "\r"}, {ordinary + std::string(300 - ordinary.size(), '\0') + "\r"},
         {query + "\r"}, {""}, {"ABCDEFGHIJ>APRS:too-long-call\r"},
         {"\r"}, {"ABC\r"}},
        {"history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL:0:" + telemetry,
         "history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:" + maxLine, "write:" + maxLine,
         "history:A:0:" + shortLine, "write:" + shortLine,
         "history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:" + query, "write:" + query,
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
        {"history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:" + telemetry,
         "history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:" + addr + maxInfo, "write:" + addr + maxInfo,
         "history:N0CALL-10:0:" + addr + shortInfo, "write:" + addr + shortInfo,
         "history:N0CALL-10:0:" + ordinary, "write:" + ordinary,
         "history:N0CALL-10:0:N0CALL-10>APRS:?APRSP", "write:N0CALL-10>APRS:?APRSP",
         "history:ABCDEFGHIJ:0:ABCDEFGHIJ>APRS:test", "write:ABCDEFGHIJ>APRS:test"},
        7);
    assert(logs.front() == "Serial task Init");
    assert(logs[1] == "Yaesu Packet: CallSign:N0CALL-10 RAW:" + ordinary);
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
            continue;
        }
        tnc2(channel);
        yaesu(channel);

        run(2, channel, {{"TN0XYZ>APRS:T#001,1,2,3,4,5,00000000\r"}},
            {"history:TN0XYZ:" + std::to_string(FILTER_TELEMETRY) +
                 ":TN0XYZ>APRS:T#001,1,2,3,4,5,00000000",
             "write:TN0XYZ>APRS:T#001,1,2,3,4,5,00000000"}, 1);

        const std::string frame("\xc0\0\xdb\xdc\xc0", 5);
        run(1, channel, {{frame}}, {}, 0);
        assert(kissBytes == frame);

        run(0, channel, {{"  AT+TEST  \n"}}, {"AT:AT+TEST"}, 0, true);
        assert(inputPort->output == "OK\r\n");
    }
    std::printf("Serial task known answers passed with %d UARTs\n", SOC_UART_NUM);
}
