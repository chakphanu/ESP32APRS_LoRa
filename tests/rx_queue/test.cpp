#include <cassert>
#include <cstring>
#include <cstdio>
#include <deque>
#include <string>
#include "AX25.h"
#include "KISS.h"
#include "CRC-CCIT.h"
#include "packet.inc"

unsigned masked;
unsigned long custom_preamble, custom_tail;
AX25Ctx AX25;
static uint8_t rfch = 1;
static float rssi = -85.5f, snr = 5.5f, freqErr = -120;
static struct { unsigned rxCount, dropCount, allCount; } status;
static std::deque<rxPkgType> records;
static auto *rxQueue = &records;
constexpr int pdPASS = 1;
static int xQueueSend(std::deque<rxPkgType> *q, const rxPkgType *pkg, int wait)
{
    assert(!masked && !wait);
    if (q->size() == 5) return 0;
    q->push_back(*pkg);
    return pdPASS;
}
#include "callback.inc"

static void stageRadio(const std::string &payload)
{
    static const uint8_t header[] = {
        0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60,
        0x90, 0xa6, 0x6a, 0xa8, 0xa2, 0x82, 0x63, 0x03, 0xf0
    };
    ax25_init(&AX25, aprs_rf_callback);
    memcpy(AX25.buf, header, sizeof(header));
    memcpy(AX25.buf + sizeof(header), payload.data(), payload.size());
    AX25.frame_len = sizeof(header) + payload.size() + 2;
}

static void receive(const std::string &payload)
{
    stageRadio(payload);
    ax25_decode(&AX25);
}

static void kissByte(uint8_t c)
{
    if (c == FEND || c == FESC)
    {
        kiss_serial(FESC);
        c = c == FEND ? TFEND : TFESC;
    }
    kiss_serial(c);
}

static void receiveKiss(const std::string &payload)
{
    // Decode a serial frame while the RF context holds another packet.
    kiss_serial(FEND);
    kiss_serial(CMD_DATA);
    uint8_t body[AX25_MAX_FRAME_LEN];
    memcpy(body, AX25.buf, 16);
    memcpy(body + 16, payload.data(), payload.size());
    for (size_t i = 0; i < 16 + payload.size(); ++i)
        kissByte(body[i]);
#if KISS_RX_WITH_FCS
    const uint16_t fcs = fcs_calc(body, 16 + payload.size());
    kissByte(fcs & 0xff);
    kissByte(fcs >> 8);
#endif
    kiss_serial(FEND);
    assert(AX25.hook == aprs_rf_callback);
    // A partial next frame cannot overwrite the most recent complete body.
    uint8_t before[KISS_MAX_PACKET_LEN], after[KISS_MAX_PACKET_LEN];
    const int n = kiss_wrapper(before);
    kiss_serial(FEND);
    kiss_serial(CMD_DATA);
    kiss_serial(0x01);
    assert(kiss_wrapper(after) == n && !memcmp(before, after, n));
    kiss_serial(FEND);
}

static void check(const std::string &expected, unsigned channel = 1)
{
    assert(!records.empty());
    auto entry = records.front();
    records.pop_front();
    assert(entry.rf.rfch == channel);
    assert(entry.annotate == (channel != 0));
    if (!channel)
        assert(!entry.rf.rssi && !entry.rf.snr && !entry.rf.freqErr);
    AX25Msg out{};
    prepareRxMessage(out, entry);
    assert(out.len == expected.size());
    assert(!memcmp(out.info, expected.data(), out.len) && out.info[out.len] == 0);
}

int main()
{
    rxQueue = nullptr;
    receive(">No queue");
    assert(status.dropCount == 1 && records.empty());
    rxQueue = &records;
    receive(">Signal ?RSSI ?SNR ?FREQ");
    rfch = 2;
    rssi = -61.0f;
    receive(">New ?RSSI");
    rfch = 1;
    stageRadio("?RSSI");
    receiveKiss(">Ignore ?RSSI");
    ax25_decode(&AX25);
    receive(">Last");
    receive(">Full");
    assert(status.allCount == 7 && status.dropCount == 2 && status.rxCount == 5);
    check(">Signal   [RSSI:-85.5dBm] [SNR:5.5dBm] [FREQERR:-120Hz]");
    check(">New [RSSI:-61.0dBm]", 2);
    check(">Ignore ?RSSI", 0);
    check("?RSSI");
    check(">Last");
    // Multiple frames from the same radio status sample retain the source.
    stageRadio(">More ?RSSI");
    ax25_decode(&AX25);
    ax25_decode(&AX25);
    check(">More [RSSI:-61.0dBm]");
    check(">More [RSSI:-61.0dBm]");
    const std::string binary(">A\0?RSSI", 8);
    receive(binary);
    check(binary);
    const std::string field = "[RSSI:-61.0dBm]";
    for (size_t n = 1; n <= 250; ++n)
    {
        const std::string prefix(n, 'A');
        const std::string original = prefix + "?RSSI";
        receive(original);
        check(n + field.size() <= 255 ? prefix + field : original);
    }
    const std::string fallback = std::string(230, 'B') + "?RSSI?FREQ";
    receive(fallback);
    check(fallback);
    for (int i = 0; i < 1000; ++i)
    {
        auto text = ">Status " + std::to_string(i);
        receive(text);
        check(text);
    }
    assert(records.empty() && !masked && status.dropCount == 2);
    puts("RX callback passed: mask, queue, RF metadata, 250 field lengths, 1000 round trips");
}
