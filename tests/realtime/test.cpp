#include <atomic>
#include <cassert>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include "app/memory_ledger.h"
#include "realtime.h"
#include "web/live.h"
#include "config/second_radio.h"

class String : public std::string
{
public:
    using std::string::string;
};

static struct
{
    unsigned clients = 0;
    std::string sent;

} ws;
bool fw::web::someoneWatches(Live kind) { assert(!locked && kind == Live::Packet); return ws.clients; }
void fw::web::showLive(Live kind, const char *text, size_t length)
{
    assert(!locked && kind == Live::Packet && ws.clients && strlen(text) == length);
    ws.sent.assign(text, length);
}

struct AsyncWebServerRequest
{
    std::unique_ptr<char, decltype(&free)> pending{nullptr, free};
    void send(char *owned) { assert(!locked); pending.reset(owned); }
    void send(int, const char *, const char *) { std::abort(); }
};

static char *beginHtmlResponse(AsyncWebServerRequest *, char *owned, size_t length)
{
    assert(!locked && strlen(owned) == length);
    return owned;
}

static long long fakeTime() { assert(!locked); return 4294967299LL; }
#define time(unused) fakeTime()
#define RF_MODE_LoRa 1
static struct { struct { uint8_t mode; } rf, rf1; } config{{RF_MODE_LoRa}, {RF_MODE_LoRa}};
#include "handlers.inc"
#undef time

static void checkHandlers()
{
    const rfRxInfoType first{1, -91.9f, 5.5f, -202.8f};
    const rfRxInfoType next{2, -64, 7, 1254};
    const std::string idle = R"({"Active":"0","rssi":"-140","snr":"0","freqErr":"0","rfch":"0","RAW":"","timeStamp":"4294967299"})";
    const std::string firstJson = R"({"Active":"1","rssi":"-91","snr":"5","freqErr":"-202","rfch":"1","RAW":"SFM1VFFBPkFQUlM6PkhlbGxv","timeStamp":"4294967299"})";
    const std::string nextJson = R"({"Active":"1","rssi":"-64","snr":"7","freqErr":"1254","rfch":"2","RAW":"VzFBVz5BUFJTOj5BAEI=","timeStamp":"4294967299"})";

    AsyncWebServerRequest a, b;
    handle_realtime(&a);
    assert(a.pending.get() == idle);
    String line("HS5TQA>APRS:>Hello");
    handle_ws(line, first, true);
    line.clear();
    assert(ws.sent.empty());
    handle_realtime(&a);
    assert(a.pending.get() == firstJson);
    handle_realtime(&b);
    assert(b.pending.get() == idle);

    ws.clients = 1;
    handle_ws(String(fw::aprs::tnc2Capacity, 'B'), first, true);
    std::string encoded;
    for (size_t i = 0; i < fw::aprs::tnc2Capacity / 3; ++i)
        encoded += "QkJC";
    assert(ws.sent.find("\"RAW\":\"" + encoded + "\"") != std::string::npos);
    const String binary("W1AW>APRS:>A\0B", 14);
    handle_ws(binary, next, true);
    assert(ws.sent == nextJson);
    handle_realtime(&b);
    assert(b.pending.get() == nextJson && a.pending.get() == firstJson);
    handle_realtime(&a);
    assert(a.pending.get() == idle);

    handle_ws("short", next, true);
    assert(ws.sent.find("REVDT0RFIEZBSUwh") != std::string::npos);
    handle_ws("HS5TQA>APRS:>Hello", first, true);
    handle_ws(binary, next, false);
    assert(ws.sent == idle);
    handle_realtime(&a);
    assert(a.pending.get() == firstJson);
    handle_realtime(&a);
    assert(a.pending.get() == idle);
    char small[10];
    assert(!fw::web::formatRealtime(small, sizeof(small), "RawOne", 6, first, true, true, 123));

    // Nothing measures the SNR of an FSK or AIS packet: never 0. Each radio has
    // its own modem.
    config.rf1.mode = 3;
    handle_ws(binary, next, true);
    assert(ws.sent == R"({"Active":"1","rssi":"-64","snr":null,"freqErr":null,"rfch":"2","RAW":"VzFBVz5BUFJTOj5BAEI=","timeStamp":"4294967299"})");
    handle_realtime(&a);
    assert(a.pending.get() == ws.sent);
    handle_ws("HS5TQA>APRS:>Hello", first, true);
    assert(ws.sent == firstJson);
    handle_ws(binary, next, false);
    assert(ws.sent == idle);
}

static void checkMailbox()
{
    constexpr int total = 20000;
    fw::web::RealtimeMailbox mailbox;
    std::atomic<bool> done{false};
    std::atomic<int> last{0};
    static std::atomic<bool> seen[total + 1]{};
    auto reader = [&] {
        fw::web::RealtimeFrame frame;
        for (;;)
        {
            const bool finished = done.load();
            if (mailbox.take(frame))
            {
                const int n = (int)frame.rf.freqErr;
                assert(n > 0 && n <= total && !seen[n].exchange(true));
                assert(frame.length == 6 + n % (fw::aprs::tnc2Capacity - 5));
                assert(frame.rf.rfch == n % 2 + 1);
                assert(frame.rf.rssi == -n && frame.rf.snr == n);
                for (size_t i = 0; i < frame.length; ++i)
                    assert(frame.raw[i] == (char)('a' + n % 26));
                ++last;
            }
            else if (finished)
                break;
        }
    };
    std::thread first(reader), second(reader);
    for (int n = 1; n <= total; ++n)
    {
        char buf[fw::aprs::tnc2Capacity];
        const size_t length = 6 + n % (sizeof(buf) - 5);
        memset(buf, 'a' + n % 26, length);
        mailbox.publish(buf, length, {(uint8_t)(n % 2 + 1), (float)-n, (float)n, (float)n});
    }
    done = true;
    first.join();
    second.join();
    assert(seen[total] && last > 0);
}

int main()
{
    checkHandlers();
    checkMailbox();
    puts("Realtime HTTP and WebSocket handlers and 20000 concurrent publications passed");
}
