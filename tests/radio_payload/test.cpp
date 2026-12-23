#include "radio_payload.h"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace fw::radio;

static void checkEmpty(Payload p)
{
    assert(p.kind == PayloadKind::Empty && !p.bytes && p.size == 0);
}

static void checkText(PollWorkspace &work)
{
    // Neither the maximum length nor the shortened text needs a terminator.
    memset(work.frame, 'A', sizeof(work.frame));
    Payload p = decodeGfsk(work, packetCapacity, false);
    assert(p.kind == PayloadKind::Tnc2 && p.size == packetCapacity);
    assert(p.bytes[packetCapacity - 1] == 'A' && work.frame[packetCapacity] == 'A');

    constexpr uint8_t text[] = {'<', 0xff, 1, 0, 'A', 0, 'B', 0x80, 0, 'C', 0};
    constexpr uint8_t compact[] = {'A', 'B', 0x80, 'C'};
    memcpy(work.frame, text, sizeof(text));
    checkEmpty(decodeLora(work, 10));
    work.frame[2] = 2;
    checkEmpty(decodeLora(work, sizeof(text)));
    work.frame[2] = 1;
    p = decodeLora(work, sizeof(text));
    assert(p.kind == PayloadKind::Tnc2 && p.size == sizeof(compact));
    assert(memcmp(p.bytes, compact, p.size) == 0);

    memcpy(work.frame, text + 3, sizeof(text) - 3);
    p = decodeGfsk(work, sizeof(text) - 3, false);
    assert(p.kind == PayloadKind::Tnc2 && p.size == sizeof(compact));
    assert(memcmp(p.bytes, compact, p.size) == 0);
    memset(work.frame, 0, sizeof(text));
    checkEmpty(decodeGfsk(work, sizeof(text), false));
    memcpy(work.frame, text, 3);
    checkEmpty(decodeLora(work, sizeof(text)));
}

// Synthetic W1AW>APRS UI frame. The information bytes include a NUL and
// control-like octets. The last two bytes are the original FCS.
static constexpr uint8_t body[] = {
    0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60, 0xae, 0x62, 0x82, 0xae,
    0x40, 0x40, 0x61, 0x03, 0xf0, 0x00, 0x7e, 0xff, 0x1b, 0xe9, 0xb7
};
static constexpr uint8_t stuffed[] = {
    0x7e, 0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60, 0xae, 0x62, 0x82, 0xae,
    0x40, 0x40, 0x61, 0x03, 0xf0, 0x00, 0xbe, 0xbe, 0xcf, 0x48, 0x5f, 0xeb, 0xe7
};

static void checkBody(Payload p)
{
    assert(p.kind == PayloadKind::Ax25 && p.size == sizeof(body));
    assert(memcmp(p.bytes, body, p.size) == 0);
}

static void checkHdlc(PollWorkspace &work)
{
    memcpy(work.frame, stuffed, sizeof(stuffed));
    checkBody(decodeLora(work, sizeof(stuffed)));
    checkBody(decodeGfsk(work, sizeof(stuffed), true));
    work.frame[1] ^= 1;
    checkEmpty(decodeLora(work, sizeof(stuffed)));
    checkEmpty(decodeGfsk(work, sizeof(stuffed), true));

    // A valid 10-byte HDLC body still fails the poller's length guard.
    constexpr uint8_t shortFrame[] = {0x7e, 0, 1, 2, 3, 4, 5, 6, 7, 0x02, 0x62, 0x7e};
    memcpy(work.frame, shortFrame, sizeof(shortFrame));
    checkEmpty(decodeLora(work, sizeof(shortFrame)));
    checkEmpty(decodeGfsk(work, sizeof(shortFrame), true));
}

static void checkG3ruh(PollWorkspace &work)
{
    // Already bit-reversed, with one lead flag. This sample only decodes
    // when the descrambler starts exactly at its first byte.
    constexpr uint8_t input[] = {
        0x80, 0x70, 0xdd, 0xfc, 0x41, 0xd1, 0x02, 0xe5, 0x20, 0x0b, 0x87, 0x4d, 0x19,
        0x65, 0xf6, 0xd9, 0x27, 0xcb, 0xa8, 0x25, 0x34, 0x19, 0x96, 0x33, 0x19, 0xfc
    };
    for (size_t offset = 0; offset <= 10; ++offset)
    {
        memset(work.frame, 0, offset);
        memcpy(work.frame + offset, input, sizeof(input));
        const Payload p = decodeG3ruh(work, sizeof(input) + offset);
        if (offset < 10)
            checkBody(p);
        else
            checkEmpty(p);
        assert(memcmp(work.frame + offset, input, sizeof(input)) == 0);
    }
    checkEmpty(decodeG3ruh(work, 1));
}

static void checkAis()
{
    // Two consecutive synthetic frames (types 1 and 14).
    uint8_t wire[] = {
        0x01, 0x01, 0x6a, 0x7a, 0x0e, 0x9d, 0x66, 0xaa, 0x15, 0x54, 0x95,
        0xdb, 0x50, 0x55, 0x6d, 0x40, 0xea, 0xb5, 0xaa, 0xaa, 0xaa, 0xaa,
        0xaa, 0xf2, 0xe3, 0x7f, 0x7f, 0x01, 0x01, 0x42, 0x7a, 0x0e, 0x9d,
        0x66, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xdc, 0x75, 0x01
    };
    constexpr uint8_t first[] = {
        0x04, 0x1d, 0x6f, 0x34, 0x54, 0x00, 0x07, 0x80, 0x04, 0x93, 0xe0, 0x01,
        0x24, 0xf8, 0x03, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, 0x17, 0x5b
    };
    constexpr uint8_t second[] = {
        0x38, 0x1d, 0x6f, 0x34, 0x54, 0x00, 0x00, 0x00, 0x00, 0x00, 0xb2, 0x0d
    };
    prepareAis(wire, sizeof(wire));
    const AisFrame a = nextAis(wire, sizeof(wire));
    assert(a.consumed == 25 && a.size + 2 == sizeof(first));
    assert(a.bytes == wire && memcmp(a.bytes, first, sizeof(first)) == 0);
    assert(wire[a.consumed] == 0xfc);
    const AisFrame b = nextAis(wire + a.consumed, sizeof(wire) - a.consumed);
    assert(b.consumed == 15 && b.size + 2 == sizeof(second));
    assert(b.bytes == wire + a.consumed && memcmp(b.bytes, second, sizeof(second)) == 0);

    uint8_t bad[sizeof(stuffed)];
    memcpy(bad, stuffed, sizeof(bad));
    bad[1] ^= 1;
    const AisFrame rejected = nextAis(bad, sizeof(bad));
    assert(!rejected.bytes && !rejected.size && rejected.consumed == sizeof(bad));
    assert(nextAis(bad, 0).consumed == 0);
}

static uint16_t fcsOf(const uint8_t *data, size_t size)
{
    uint16_t crc = 0xffff;
    for (size_t i = 0; i < size; ++i)
    {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1;
    }
    return ~crc;
}

// A frame ends at its closing flag, also when the bytes so far happen to carry
// their own FCS.
static void checkAisEarlyResidue()
{
    uint8_t frame[25];
    for (size_t i = 0; i < sizeof(frame); ++i)
        frame[i] = uint8_t(0x11 + 7 * i);
    const uint16_t early = fcsOf(frame, 12);
    frame[12] = early & 0xff;
    frame[13] = early >> 8;
    const uint16_t fcs = fcsOf(frame, sizeof(frame) - 2);
    frame[sizeof(frame) - 2] = fcs & 0xff;
    frame[sizeof(frame) - 1] = fcs >> 8;

    uint8_t wire[64] = {};
    size_t at = 0;
    const auto put = [&](bool bit) {
        wire[at / 8] |= uint8_t(bit) << (at % 8);
        ++at;
    };
    const auto flag = [&] {
        for (int bit = 0; bit < 8; ++bit)
            put((0x7e >> bit) & 1);
    };
    flag();
    int ones = 0;
    for (uint8_t byte : frame)
        for (int bit = 0; bit < 8; ++bit)
        {
            const bool value = (byte >> bit) & 1;
            put(value);
            ones = value ? ones + 1 : 0;
            if (ones == 5)
            {
                put(false);
                ones = 0;
            }
        }
    flag();
    const AisFrame got = nextAis(wire, sizeof(wire));
    assert(got.bytes && got.size == sizeof(frame) - 2);
    assert(memcmp(got.bytes, frame, sizeof(frame)) == 0);
}

static void checkEncode(PollWorkspace &work)
{
    constexpr uint8_t wire[] = {
        0x01, 0x0e, 0x91, 0x6f, 0x5f, 0x43, 0x5a, 0x95, 0x2f, 0x4b, 0x0f,
        0xf9, 0xd1, 0x37, 0x55, 0x1d, 0xd5, 0x87, 0x41, 0xe1, 0x17, 0x4f,
        0xd5, 0xfa, 0x1f, 0xa0, 0x09, 0xd8, 0x2f, 0x68, 0xd1, 0x29
    };
    static_assert(sizeof(wire) == g3ruhPrefix + sizeof(stuffed));
    memset(work.frame, 0x7e, g3ruhPrefix);
    memcpy(work.frame + g3ruhPrefix, stuffed, sizeof(stuffed));
    encodeG3ruh(work.frame, sizeof(wire));
    assert(memcmp(work.frame, wire, sizeof(wire)) == 0);

    memset(work.frame, 0x12, sizeof(work.frame));
    encodeGfsk(work.frame, txCapacity);
    for (uint8_t b : work.frame)
        assert(b == 0x48);
}

int main()
{
    PollWorkspace work{};
    checkText(work);
    checkHdlc(work);
    checkG3ruh(work);
    checkAis();
    checkAisEarlyResidue();
    checkEncode(work);
    checkEmpty(decodeLora(work, 0));
    checkEmpty(decodeGfsk(work, 0, true));
    checkEmpty(decodeG3ruh(work, 0));
    checkEmpty(decodeLora(work, packetCapacity + 1));
    checkEmpty(decodeGfsk(work, packetCapacity + 1, true));
    checkEmpty(decodeG3ruh(work, packetCapacity + 1));
    assert(nextAis(work.frame, packetCapacity + 1).consumed == 0);
    puts("Radio payload tests passed");
}
