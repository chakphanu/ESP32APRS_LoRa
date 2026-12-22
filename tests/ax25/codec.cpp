// Standalone codec regression tests. No radio, SPI or FreeRTOS required.
#include "AX25.h"
#include "CRC-CCIT.h"
#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { printf("FAIL line %d: %s\n", __LINE__, #expr); return false; } } while (0)

static bool checkFrame(const char *tnc2, size_t expected, const uint8_t *golden = nullptr)
{
    ax25frame frame;
    AX25Ctx ctx{};
    uint8_t encoded[AX25_MAX_FRAME_LEN + 1];
    uint8_t decoded[AX25_MAX_FRAME_LEN];
    size_t decodedLen = 0;

    CHECK(ax25_encode(frame, tnc2, strlen(tnc2)));
    memset(encoded, 0x55, sizeof(encoded));
    CHECK(hdlcFrame(encoded, expected, &ctx, &frame) == expected);
    CHECK(encoded[expected] == 0x55);
    if (golden)
        CHECK(memcmp(encoded, golden, expected) == 0);
    hdlcDecodeAX25(decoded, decodedLen, encoded, expected);
    CHECK(decodedLen > 0 && decodedLen == ctx.frame_len);
    CHECK(memcmp(decoded, ctx.buf, decodedLen) == 0);

    uint8_t tx[255];
    CHECK(ax25_encode_tnc2(tx, sizeof(tx), tnc2, strlen(tnc2)) == expected);
    CHECK(memcmp(encoded, tx, expected) == 0);

    // A valid FCS can precede the final flag. The whole frame must fit.
    encoded[expected - 1] = 0x55;
    CHECK(hdlcFrame(encoded, expected - 1, &ctx, &frame) == 0);
    CHECK(encoded[expected - 1] == 0x55);
    CHECK(ctx.frame_len == 0);
    return true;
}

// Builds an HDLC bit stream, LSB first, without the firmware encoder.
struct Stream {
    uint8_t bytes[600] = {};
    size_t bits = 0;
    unsigned ones = 0;

    void push(unsigned bit)
    {
        bytes[bits / 8] |= bit << (bits % 8);
        ++bits;
    }
    void flag()
    {
        for (unsigned j = 0; j < 8; ++j)
            push((0x7e >> j) & 1);
        ones = 0;
    }
    void data(const uint8_t *p, size_t n)
    {
        for (size_t i = 0; i < n; ++i)
            for (unsigned j = 0; j < 8; ++j)
            {
                const unsigned bit = (p[i] >> j) & 1;
                push(bit);
                ones = bit ? ones + 1 : 0;
                if (ones == 5)
                {
                    push(0);
                    ones = 0;
                }
            }
    }
    size_t size() const { return (bits + 7) / 8; }
};

static bool decodesTo(Stream &s, size_t length, const AX25Ctx &ctx)
{
    uint8_t out[sizeof(s.bytes)];
    size_t n = 0;
    hdlcDecodeAX25(out, n, s.bytes, length);
    return n == ctx.frame_len && memcmp(out, ctx.buf, n) == 0;
}

static bool rejects(Stream &s, size_t length)
{
    uint8_t out[sizeof(s.bytes)];
    size_t n = 1;
    hdlcDecodeAX25(out, n, s.bytes, length);
    return n == 0;
}

static bool build(AX25Ctx &ctx, const char *tnc2)
{
    ax25frame frame;
    return ax25_encode(frame, tnc2, strlen(tnc2)) && ax25_build_frame(ctx, frame);
}

// A frame ends at its closing flag, and only there is the FCS checked.
static bool checkFrameEnd()
{
    // 62 information characters. The CRC residue of this frame also matches
    // after 82 of its 88 bytes.
    AX25Ctx ctx{};
    CHECK(build(ctx, "W1AW>APRS,W1BC:>0000000000000000000000000000000000000000000000000000705 end000"));
    CHECK(ctx.frame_len == 88);
    constexpr size_t early = 82;
    uint16_t crc = CRC_CCIT_INIT_VAL;
    for (size_t i = 0; i < early; ++i)
        crc = update_crc_ccit(ctx.buf[i], crc);
    CHECK(crc == 0xf0b8);

    Stream whole;
    whole.flag();
    whole.data(ctx.buf, ctx.frame_len);
    whole.flag();
    CHECK(decodesTo(whole, whole.size(), ctx));
    CHECK(checkFrame("W1AW>APRS,W1BC:>0000000000000000000000000000000000000000000000000000705 end000",
                     whole.size()));

    // Damage after the early match, and input cut after it.
    uint8_t body[AX25_MAX_FRAME_LEN];
    memcpy(body, ctx.buf, ctx.frame_len);
    body[early + 1] ^= 1;
    Stream damaged;
    damaged.flag();
    damaged.data(body, ctx.frame_len);
    damaged.flag();
    CHECK(rejects(damaged, damaged.size()));
    Stream cut;
    cut.flag();
    cut.data(ctx.buf, early + 2);
    CHECK(rejects(cut, cut.size()));
    cut.flag();
    CHECK(rejects(cut, cut.size()));

    // Without a closing flag the frame ends where the input ends.
    Stream open;
    open.flag();
    open.data(ctx.buf, ctx.frame_len);
    CHECK(decodesTo(open, open.size(), ctx));
    for (unsigned flagBits = 1; flagBits < 8; ++flagBits)
    {
        Stream partial = open;
        for (unsigned j = 0; j < flagBits; ++j)
            partial.push((0x7e >> j) & 1);
        CHECK(decodesTo(partial, partial.size(), ctx));
    }
    CHECK(rejects(open, open.size() - 2));

    // Preamble flags, then two frames that share one flag.
    AX25Ctx other{};
    CHECK(build(other, "HS5TQA-1>APRS,WIDE1-1:>On air"));
    Stream pair;
    for (int i = 0; i < 4; ++i)
        pair.flag();
    pair.data(ctx.buf, ctx.frame_len);
    pair.flag();
    pair.data(other.buf, other.frame_len);
    pair.flag();
    CHECK(decodesTo(pair, pair.size(), ctx));

    // A damaged frame ends at its flag, and the next one is still found.
    Stream second;
    second.flag();
    second.data(body, ctx.frame_len);
    second.flag();
    second.data(other.buf, other.frame_len);
    second.flag();
    CHECK(decodesTo(second, second.size(), other));

    // Noise between two flags, longer than the shortest frame.
    static const uint8_t noise[14] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14};
    Stream noisy;
    noisy.flag();
    noisy.data(noise, sizeof(noise));
    noisy.flag();
    noisy.data(ctx.buf, ctx.frame_len);
    noisy.flag();
    CHECK(decodesTo(noisy, noisy.size(), ctx));

    // Seven ones abort a frame. The next flag starts a new one.
    Stream aborted;
    aborted.flag();
    aborted.data(ctx.buf, 40);
    for (int i = 0; i < 8; ++i)
        aborted.push(1);
    CHECK(rejects(aborted, aborted.size()));
    aborted.flag();
    aborted.data(other.buf, other.frame_len);
    aborted.flag();
    CHECK(decodesTo(aborted, aborted.size(), other));

    // Bit stuffing in the FCS. These end in five ones, so a zero is stuffed
    // between the last FCS bit and the closing flag.
    static const char *const stuffed[] = {
        "W1AW>APRS,W1BC:>0000000000000000000000000000000000000000000000000000028 end000",
        "W1AW>APRS,W1BC:>0000000000000000000000000000000000000000000000000000043 end000",
        "W1AW>APRS,W1BC:>0000000000000000000000000000000000000000000000000000064 end000",
    };
    for (const char *line : stuffed)
    {
        CHECK(build(ctx, line));
        CHECK((ctx.buf[ctx.frame_len - 1] & 0xf8) == 0xf8);
        Stream s;
        s.flag();
        s.data(ctx.buf, ctx.frame_len);
        s.flag();
        CHECK(decodesTo(s, s.size(), ctx));
        uint8_t tx[255];
        const size_t n = ax25_encode_tnc2(tx, sizeof(tx), line, strlen(line));
        CHECK(n == s.size());
        uint8_t out[255];
        size_t decoded = 0;
        hdlcDecodeAX25(out, decoded, tx, n);
        CHECK(decoded == ctx.frame_len && memcmp(out, ctx.buf, decoded) == 0);
    }
    return true;
}

bool runAx25Tests()
{
    // Captured with the original encoder given sufficient output space.
    static const uint8_t golden[] = {
        0x7e, 0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60, 0xae, 0x62, 0x82, 0xae,
        0x40, 0x40, 0x60, 0xae, 0x62, 0x84, 0x86, 0x40, 0x40, 0x61, 0x03, 0xf0,
        0x3e, 0x9e, 0xdc, 0x40, 0xc2, 0xd2, 0xe4, 0xc0, 0xeb, 0xfd, 0xfc
    };
    const char *rf1 = "W1AW>APRS,W1BC:>On air";
    const char *rf2 = "W1AW>APRS,W1BC,W2BC,W3BC:>On air";
    uint8_t packet[255];
    CHECK(ax25_encode_tnc2(packet, strlen(rf1) + 10, rf1, strlen(rf1)) == 0);
    CHECK(ax25_encode_tnc2(packet, strlen(rf2) + 16, rf2, strlen(rf2)) == 0);
    CHECK(checkFrame(rf1, sizeof(golden), golden));
    CHECK(checkFrame(rf2, 49));
    CHECK(checkFrame("N0CALL-15>APRS:>On air", 28));
    CHECK(checkFrame("HS5TQA-1>APRS,WIDE1-1:>On air", 35));

    // Independent UI frame from pyham-ax25 1.0.3 (legacy C bits), FCS
    // from crccheck 1.3.1 CRC-16/IBM-SDLC, then LSB-first HDLC stuffing.
    // The H bit is in the first repeater SSID octet, after all six letters.
    static const uint8_t repeated[] = {
        0x7e, 0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60, 0xae, 0x62, 0x82, 0xae,
        0x40, 0x40, 0x60, 0x90, 0xa6, 0x60, 0x82, 0x84, 0x86, 0xe0, 0xae, 0x92,
        0x88, 0x8a, 0x64, 0x40, 0x63, 0x03, 0xf0, 0x3e, 0x9e, 0xdc, 0x40, 0xc2,
        0xd2, 0xe4, 0x98, 0x9b, 0xfc, 0xfc
    };
    CHECK(checkFrame("W1AW>APRS,HS0ABC*,WIDE2-1:>On air", sizeof(repeated), repeated));

    char line[300] = "W1AW>APRS:>";
    const size_t prefix = strlen(line);
    memset(line + prefix, 'A', 234);
    line[prefix + 234] = 0;
    CHECK(ax25_encode_tnc2(packet, sizeof(packet), line, strlen(line)) == 0);
    line[prefix + 233] = 0;
    CHECK(ax25_encode_tnc2(packet, sizeof(packet), line, strlen(line)) == 255);
    CHECK(checkFrame(line, 255));
    line[prefix + 227] = 0;
    CHECK(ax25_encode_tnc2(packet, 248, line, strlen(line)) == 0);
    line[prefix + 226] = 0;
    CHECK(ax25_encode_tnc2(packet, 248, line, strlen(line)) == 248);
    line[prefix + 43] = 0;
    CHECK(ax25_encode_tnc2(packet, 64, line, strlen(line)) == 0);
    line[prefix + 42] = 0;
    CHECK(ax25_encode_tnc2(packet, 64, line, strlen(line)) == 64);

    // Local RX needs only the unstuffed body, even when it exceeds the TX limit.
    ax25frame frame;
    AX25Ctx ctx{};
    memset(line + prefix, 'A', AX25_MAX_INFO_LEN);
    line[prefix + AX25_MAX_INFO_LEN] = 0;
    CHECK(ax25_encode(frame, line, strlen(line)));
    CHECK(frame.truncated);
    CHECK(!ax25_build_frame(ctx, frame));
    line[prefix + AX25_MAX_INFO_LEN - 1] = 0;
    CHECK(ax25_encode(frame, line, strlen(line)));
    CHECK(ax25_build_frame(ctx, frame));
    CHECK(ctx.frame_len == AX25_MIN_FRAME_LEN + AX25_MAX_INFO_LEN);
    CHECK(frame.data[AX25_MAX_INFO_LEN] == 0);

    // An SSID of any length, as a line from outside can have it.
    char digits[201];
    memset(digits, '1', sizeof(digits) - 1);
    digits[sizeof(digits) - 1] = 0;
    const char *const forms[] = {"W1AW-%s>APRS:>On air", "W1AW>APRS-%s:>On air", "W1AW>APRS,W1BC-%s:>On air"};
    for (const char *form : forms)
    {
        CHECK(ax25_encode(frame, line, snprintf(line, sizeof(line), form, digits)));
        CHECK(!strcmp(frame.header[1].addr, "W1AW") && !strcmp(frame.data, ">On air"));
    }

    const char *fullPath = "W1AW>APRS,W1BC,W2BC,W3BC,W4BC,W5BC,W6BC,W7BC,W8BC:>On air";
    CHECK(ax25_encode(frame, fullPath, strlen(fullPath)));
    CHECK(ax25_build_frame(ctx, frame));
    CHECK(ctx.buf[69] & 1);
    const char *extraHop = "W1AW>APRS,W1BC,W2BC,W3BC,W4BC,W5BC,W6BC,W7BC,W8BC,W9BC:>On air";
    CHECK(ax25_encode_tnc2(packet, sizeof(packet), extraHop, strlen(extraHop)) == 0);
    CHECK(checkFrameEnd());
    return true;
}

#ifndef ESP_PLATFORM
int main()
{
    if (!runAx25Tests())
        return 1;
    puts("AX.25 codec tests passed");
    return 0;
}
#endif
