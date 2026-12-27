#include <cassert>
#include <cstring>
#include <cstdio>
#include <deque>
#include <string>
#include <vector>
#include "AX25.h"
#include "KISS.h"
#include "CRC-CCIT.h"
#include "aprs/rx_internal.h"
#include "app/statistics.h"
#include <freertos/queue.h>

unsigned masked;
static AX25Ctx AX25;
static rfRxInfoType pollRx{1, -85.5f, 5.5f, -120, 3809, 8, true};
const rfRxInfoType &APRS_frameRxInfo() { return pollRx; }
statusType status;
static std::deque<rxPkgType> records;
QueueHandle_t xQueueCreateStatic(UBaseType_t depth, size_t size, uint8_t *storage, StaticQueue_t *control)
{
    assert(depth == 5 && size == sizeof(rxPkgType) && storage && control);
    return &records;
}
int xQueueSend(QueueHandle_t q, const rxPkgType *pkg, int wait)
{
    assert(!masked && !wait);
    if (q->size() == 5) return 0;
    q->push_back(*pkg);
    return pdPASS;
}
int xQueueReceive(QueueHandle_t q, rxPkgType *pkg, int wait)
{
    assert(!masked && !wait);
    if (q->empty()) return 0;
    *pkg = q->front();
    q->pop_front();
    return pdPASS;
}

using Bytes = std::vector<uint8_t>;
static KissParser uart, bt;

// HS5TQA-1>APRS. Keep the command/response bits in the wire fixture,
// including the opposite polarity on the repeated path.
static Bytes body(const std::string &info, bool fullPath = false)
{
    Bytes raw = {
        0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0xe0,
        0x90, 0xa6, 0x6a, 0xa8, 0xa2, 0x82, 0x63
    };
    if (fullPath)
    {
        raw[6] = 0x60;
        raw[13] = 0xe2;
        for (unsigned i = 0; i < AX25_MAX_RPT; ++i)
        {
            // Two used WIDE1-1 hops followed by six WIDE1-15 hops.
            raw.insert(raw.end(), {0xae, 0x92, 0x88, 0x8a, 0x62, 0x40});
            raw.push_back(i < 2 ? 0xe2 : (i == AX25_MAX_RPT - 1 ? 0x7f : 0x7e));
        }
    }
    raw.insert(raw.end(), {0x03, 0xf0});
    raw.insert(raw.end(), info.begin(), info.end());
    return raw;
}

static void appendFcs(Bytes &raw)
{
    const uint16_t fcs = fcs_calc(raw.data(), raw.size());
    raw.push_back(fcs & 0xff);
    raw.push_back(fcs >> 8);
}

// Independently frame the input and expected output. RX may include FCS,
// but KISS output always carries exactly the body with no FCS.
static Bytes wire(Bytes raw, bool withFcs = KISS_RX_WITH_FCS)
{
    if (withFcs)
        appendFcs(raw);
    Bytes bytes{FEND, CMD_DATA};
    for (uint8_t c : raw)
    {
        if (c == FEND || c == FESC)
        {
            bytes.push_back(FESC);
            c = c == FEND ? TFEND : TFESC;
        }
        bytes.push_back(c);
    }
    bytes.push_back(FEND);
    return bytes;
}

static void feed(KissParser &parser, const Bytes &bytes)
{
    for (uint8_t c : bytes)
        parser.feed(c);
}

static void stageRadio(Bytes raw)
{
    appendFcs(raw);
    assert(raw.size() <= sizeof(AX25.buf));
    ax25_init(&AX25, aprs_rf_callback);
    memcpy(AX25.buf, raw.data(), raw.size());
    AX25.frame_len = raw.size();
}

static void receive(const std::string &payload)
{
    stageRadio(body(payload));
    ax25_decode(&AX25);
}

static void check(const std::string &original, const std::string &expected,
                  unsigned channel = 1, bool fullPath = false)
{
    assert(!records.empty());
    rxPkgType entry;
    assert(receiveRxPacket(entry));
    assert(entry.rf.rfch == channel && entry.rf.lora == (channel != 0));
    if (!channel)
        assert(!entry.rf.rssi && !entry.rf.snr && !entry.rf.freqErr && !entry.rf.airtimeMs && !entry.rf.codingRate);
    else
        assert(entry.rf.airtimeMs == (channel == 2 ? 41u : 3809u) && entry.rf.codingRate == (channel == 2 ? 5 : 8));

    const Bytes raw = body(original, fullPath);
    const Bytes framed = wire(raw, false);
    const auto checkRaw = [&] {
        assert(entry.body.length == raw.size());
        assert(entry.body.rptCount == (fullPath ? AX25_MAX_RPT : 0));
        assert(!memcmp(entry.body.data, raw.data(), raw.size()));
        uint8_t output[KISS_MAX_PACKET_LEN];
        const size_t written = kiss_wrapper(output, entry.body);
        assert(written == framed.size() && !memcmp(output, framed.data(), written));
    };
    checkRaw();
    AX25Msg out{};
    prepareRxMessage(out, entry);
    assert(!strcmp(out.src.call, "HS5TQA") && out.src.ssid == 1);
    assert(!strcmp(out.dst.call, "APRS") && out.dst.ssid == 0);
    assert(out.ctrl == AX25_CTRL_UI && out.pid == AX25_PID_NOLAYER3);
    assert(out.rpt_count == entry.body.rptCount);
    if (fullPath)
    {
        assert(out.rpt_flags == 3);
        for (unsigned i = 0; i < out.rpt_count; ++i)
        {
            assert(!strcmp(out.rpt_list[i].call, "WIDE1"));
            assert(out.rpt_list[i].ssid == (i < 2 ? 1 : 15));
        }
    }
    assert(out.len == expected.size());
    assert(!memcmp(out.info, expected.data(), out.len) && out.info[out.len] == 0);
    checkRaw();
}

static void checkKissSize()
{
    const std::string maximum(AX25_MAX_INFO_LEN, 'x');
    for (bool fullPath : {false, true})
    {
        feed(uart, wire(body(maximum, fullPath)));
        check(maximum, maximum, 0, fullPath);
        for (size_t size : {size_t(AX25_MAX_INFO_LEN + 1), size_t(350)})
        {
            const unsigned before = status.allCount;
            feed(uart, wire(body(std::string(size, 'x'), fullPath)));
            feed(uart, wire(body(">Next")));
            assert(status.allCount == before + 1);
            check(">Next", ">Next", 0);
            assert(records.empty());
        }
    }

    // RF still queues the complete body and bounds the decoded copy.
    receive(maximum + "y");
    check(maximum + "y", maximum);
}

static void checkKissDelimiters()
{
    for (bool shared : {true, false})
    {
        Bytes next = wire(body(">Next"));
        if (shared)
            next.erase(next.begin());

        // One delimiter can end a valid frame and start the next one.
        feed(uart, wire(body(">First")));
        feed(uart, next);
        check(">First", ">First", 0);
        check(">Next", ">Next", 0);

        // The prefix (including its optional FCS) is otherwise valid.
        Bytes cut = wire(body(">Cut"));
        cut.insert(cut.end() - 1, FESC);
        feed(uart, cut);
        assert(records.empty());
        feed(uart, next);
        check(">Next", ">Next", 0);
        assert(records.empty());
    }
}

static void checkCommands()
{
    const unsigned before = status.allCount;
    feed(uart, {FEND, CMD_TXDELAY, 42, FEND, FEND, CMD_TXTAIL, 9, FEND});
    feed(uart, {FEND, CMD_P, 123, FEND, FEND, CMD_SLOTTIME, 25, FEND});
    assert(uart.preambleMs == 420 && uart.tailMs == 90);
    assert(uart.persistence == 123 && uart.slotTimeMs == 250);
    assert(bt.preambleMs == 350 && bt.tailMs == 50);
    assert(bt.persistence == 63 && bt.slotTimeMs == 200);
    feed(bt, {FEND, CMD_P, 17, FEND});
    assert(bt.persistence == 17 && uart.persistence == 123);
    feed(bt, {FEND, CMD_FULLDUPLEX, 1, FEND});
    assert(records.empty() && status.allCount == before);
}

static void checkInterleaved()
{
    std::string maximum(AX25_MAX_INFO_LEN, 'x');
    for (size_t i = 0; i < maximum.size(); ++i)
        maximum[i] = i % 2 ? FEND : FESC;
    maximum[100] = 0;
    const std::string binary(">A\0?RSSI\xc0\xdb", 10);
    const Bytes longFrame = wire(body(maximum, true));
    const Bytes shortFrame = wire(body(binary));
    for (int round = 0; round < 2; ++round)
    {
        KissParser &a = round ? uart : bt;
        KissParser &b = round ? bt : uart;
        stageRadio(body(">RF ?RSSI", true));
        for (size_t i = 0; i < longFrame.size(); ++i)
        {
            a.feed(longFrame[i]);
            if (i < shortFrame.size())
                b.feed(shortFrame[i]);
        }
        assert(AX25.hook == aprs_rf_callback);
        ax25_decode(&AX25);
        feed(b, wire(body(">Next")));
        feed(b, wire(body(">Again")));
        const unsigned drops = status.dropCount;
        feed(a, wire(body(">Drop newest")));
        assert(records.size() == 5 && status.dropCount == drops + 1);
        check(binary, binary, 0);
        check(maximum, maximum, 0, true);
        check(">RF ?RSSI", ">RF [RSSI:-61.0dBm]", 1, true);
        check(">Next", ">Next", 0);
        check(">Again", ">Again", 0);
    }
}

int main()
{
    receive(">No queue");
    assert(status.dropCount == 1 && records.empty());
    initRxQueue();
    receive(">Signal ?RSSI ?SNR ?FREQ");
    pollRx.rfch = 2;
    pollRx.rssi = -61.0f;
    pollRx.airtimeMs = 41;
    pollRx.codingRate = 5;
    receive(">New ?RSSI");
    pollRx.rfch = 1;
    pollRx.airtimeMs = 3809;
    pollRx.codingRate = 8;
    stageRadio(body("?RSSI"));
    feed(uart, wire(body(">Ignore ?RSSI")));
    ax25_decode(&AX25);
    receive(">Last");
    receive(">Full");
    assert(status.allCount == 7 && status.dropCount == 2 && status.rxCount == 5 && radioFrames() == 6); // One came from a PC.
    check(">Signal ?RSSI ?SNR ?FREQ", ">Signal   [RSSI:-85.5dBm] [SNR:5.5dBm] [FREQERR:-120Hz]");
    check(">New ?RSSI", ">New [RSSI:-61.0dBm]", 2);
    check(">Ignore ?RSSI", ">Ignore ?RSSI", 0);
    check("?RSSI", "?RSSI");
    check(">Last", ">Last");
    stageRadio(body(">More ?RSSI"));
    ax25_decode(&AX25);
    ax25_decode(&AX25);
    check(">More ?RSSI", ">More [RSSI:-61.0dBm]");
    check(">More ?RSSI", ">More [RSSI:-61.0dBm]");
    const std::string binary(">A\0?RSSI", 8);
    receive(binary);
    check(binary, binary);
    const std::string field = "[RSSI:-61.0dBm]";
    for (size_t n = 1; n <= 250; ++n)
    {
        const std::string prefix(n, 'A');
        const std::string original = prefix + "?RSSI";
        receive(original);
        check(original, n + field.size() <= AX25_MAX_INFO_LEN ? prefix + field : original);
    }
    const std::string fallback = std::string(230, 'B') + "?RSSI?FREQ";
    receive(fallback);
    check(fallback, fallback);
    checkKissSize();
    checkKissDelimiters();
    checkCommands();
    checkInterleaved();
    for (int i = 0; i < 1000; ++i)
    {
        auto text = ">Status " + std::to_string(i);
        receive(text);
        check(text, text);
    }
    assert(records.empty() && !masked && status.dropCount == 4);
    assert(status.allCount == status.rxCount + status.dropCount);
    printf("RX passed (FCS=%d): 2 streams, raw KISS, 8 hops, 256 bytes, drops, commands, 1000 round trips\n", KISS_RX_WITH_FCS);
}
