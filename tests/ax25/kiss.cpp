// Check KISS ingress, KISS re-encoding and the RF decoder independently.
#include "KISS.h"
#include "CRC-CCIT.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); return false; } } while (0)

AX25Ctx AX25;
static KissParser serial;
static AX25Body original;
static AX25Msg received;
static unsigned callbacks;

void aprs_msg_callback(const AX25FrameView &frame)
{
    ++callbacks;
    original.assign(frame);
    ax25_unpack(received, frame);
}

static size_t wrap(uint8_t *out, const uint8_t *body, size_t len)
{
    size_t n = 0;
    out[n++] = FEND;
    out[n++] = CMD_DATA;
    for (size_t i = 0; i < len; ++i)
    {
        if (body[i] == FEND || body[i] == FESC)
        {
            out[n++] = FESC;
            out[n++] = body[i] == FEND ? TFEND : TFESC;
        }
        else
            out[n++] = body[i];
    }
    out[n++] = FEND;
    return n;
}

static bool checkPacket(const uint8_t *payload, size_t len)
{
    // HS5TQA-1>APRS with UI control and no layer 3 protocol.
    uint8_t body[AX25_MAX_FRAME_LEN] = {0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60,
                        0x90, 0xa6, 0x6a, 0xa8, 0xa2, 0x82, 0x63, 0x03, 0xf0};
    memcpy(body + 16, payload, len);
    const size_t bodyLen = 16 + len;
    const uint16_t fcs = fcs_calc(body, bodyLen);
    body[bodyLen] = fcs & 0xff;
    body[bodyLen + 1] = fcs >> 8;
    uint8_t input[KISS_MAX_PACKET_LEN], output[KISS_MAX_PACKET_LEN], expected[KISS_MAX_PACKET_LEN];
    const size_t expectedLen = wrap(expected, body, bodyLen);
#if KISS_RX_WITH_FCS
    const size_t inputLen = wrap(input, body, bodyLen + 2);
#else
    const size_t inputLen = wrap(input, body, bodyLen);
#endif
    callbacks = 0;
    for (size_t i = 0; i < inputLen; ++i)
        serial.feed(input[i]);
    CHECK(callbacks == 1);
    CHECK(strcmp(received.src.call, "HS5TQA") == 0 && received.src.ssid == 1);
    CHECK(received.len == len && memcmp(received.info, payload, len) == 0);
    AX25Msg queued;
    ax25_unpack(queued, original);
    CHECK(queued.len == len && memcmp(queued.info, received.info, len) == 0);
    CHECK(queued.src.ssid == received.src.ssid && !strcmp(queued.src.call, received.src.call));
    CHECK(kiss_wrapper(output, original) == expectedLen);
    CHECK(memcmp(output, expected, expectedLen) == 0);

#if KISS_RX_WITH_FCS
    // This ordinary status frame has no trailing FCS in the KISS output.
    if (len == 9)
    {
        for (size_t i = 0; i < expectedLen; ++i)
            serial.feed(output[i]);
        CHECK(callbacks == 1);
    }
#endif

    // RF always passes the two FCS bytes, regardless of the KISS option.
    ax25_init(&AX25, aprs_msg_callback);
    AX25.frame_len = bodyLen + 2;
    memcpy(AX25.buf, body, AX25.frame_len);
    ax25_decode(&AX25);
    CHECK(callbacks == 2);
    CHECK(received.len == len && memcmp(received.info, payload, len) == 0);
    CHECK(kiss_wrapper(output, original) == expectedLen);
    CHECK(memcmp(output, expected, expectedLen) == 0);
    return true;
}

static bool checkViewLifetime()
{
    // A repeated hop followed by a binary payload. The callback must not
    // retain pointers into a parser that starts its next frame immediately.
    uint8_t bytes[] = {0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60,
                       0x90, 0xa6, 0x6a, 0xa8, 0xa2, 0x82, 0x62,
                       0xae, 0x92, 0x88, 0x8a, 0x62, 0x40, 0xe3,
                       0x03, 0xf0, 0x00, 0xff};
    AX25Msg msg;
    ax25_unpack(msg, AX25FrameView{bytes, sizeof(bytes), 1});
    memset(bytes, 0, sizeof(bytes));
    CHECK(msg.rpt_count == 1 && msg.rpt_flags == 1 && !strcmp(msg.rpt_list[0].call, "WIDE1"));
    CHECK(msg.len == 2 && !msg.info[0] && msg.info[1] == 0xff);

    const AX25FrameView invalid[] = {{nullptr, 23, 1}, {bytes, 22, 1},
                                     {bytes, AX25_MAX_FRAME_LEN + 1, 1}, {bytes, sizeof(bytes), AX25_MAX_RPT + 1}};
    for (const auto &view : invalid)
    {
        memset(&msg, 0x55, sizeof(msg));
        ax25_unpack(msg, view);
        CHECK(!msg.len && !msg.src.call[0] && !msg.rpt_count && !msg.info[0]);
    }
    return true;
}

bool runKissTests()
{
    CHECK(checkViewLifetime());
    const uint8_t status[] = ">RX check";
    const uint8_t escaped[] = {'>', 'A', FEND, FESC};
    // CD 34 also happens to be the FCS of the header plus ">RX check".
    // These bytes are information, even when they look like a valid FCS.
    const uint8_t matching[] = ">RX check\xcd\x34";
    CHECK(checkPacket(status, sizeof(status) - 1));
    CHECK(checkPacket(matching, sizeof(matching) - 1));
    CHECK(checkPacket(status, 1));
    CHECK(checkPacket(status, 0));
    CHECK(checkPacket(escaped, sizeof(escaped)));
    // APRS101: the information field holds up to 256 bytes.
    static uint8_t full[256];
    for (size_t i = 0; i < sizeof(full); ++i)
        full[i] = i % 2 ? FESC : FEND;
    serial.feed(FEND);
    serial.feed(FEND);
    CHECK(checkPacket(full, sizeof(full)));
    CHECK(checkPacket(status, sizeof(status) - 1));
    return true;
}

#ifndef ESP_PLATFORM
int main()
{
    if (!runKissTests())
        return 1;
    puts("KISS payload tests passed");
    return 0;
}
#endif
