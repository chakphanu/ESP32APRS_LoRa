#include "ModemBits.hpp"
#include "AX25.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static void checkTransforms()
{
    // Independent LSB-first vectors. The scrambler uses a 17-bit delay
    // line initially full of ones, with feedback at delays 12 and 17.
    static constexpr uint8_t input[] = {0x00, 0x7e, 0xff, 0x81, 0x80, 0x55, 0xaa, 0x01, 0x3f};
    static constexpr uint8_t encoded[] = {0xaa, 0x80, 0xff, 0xd5, 0x2a, 0x66, 0x33, 0xaa, 0xbf};
    static constexpr uint8_t decoded[] = {0xff, 0x7d, 0xfe, 0x7d, 0x7e, 0x01, 0x01, 0xfd, 0xbe};
    static constexpr uint8_t scrambled[] = {0x00, 0x8e, 0x1e, 0x75, 0xec, 0x78, 0xfc, 0x37, 0xb8};
    static constexpr uint8_t descrambled[] = {0x00, 0x8e, 0x1e, 0x8a, 0x61, 0x5e, 0xf3, 0x0f, 0x71};
    static constexpr uint8_t reversed[] = {0x00, 0x7e, 0xff, 0x81, 0x01, 0xaa, 0x55, 0x80, 0xfc};

    // Each call starts a fresh stream. Test shorter prefixes after longer
    // calls and leave the rest of each destination unchanged, including n=0.
    auto verify = [](auto transform, const uint8_t (&expected)[sizeof(input)]) {
        for (int n = sizeof(input); n >= 0; --n)
        {
            uint8_t src[sizeof(input)], dst[sizeof(input) + 1];
            memcpy(src, input, sizeof(src));
            memset(dst, 0xa5, sizeof(dst));
            transform(src, dst, n);
            assert(memcmp(src, input, sizeof(src)) == 0);
            assert(memcmp(dst, expected, n) == 0);
            for (size_t i = n; i < sizeof(dst); ++i)
                assert(dst[i] == 0xa5);

            transform(src, src, n);
            assert(memcmp(src, expected, n) == 0);
            assert(memcmp(src + n, input + n, sizeof(src) - n) == 0);
        }
    };
    verify(NRZIEncode, encoded);
    verify(NRZIDecode, decoded);
    verify(lfsr_scramble, scrambled);
    verify(lfsr_descramble, descrambled);
    verify(flipBit, reversed);
}

static void checkG3ruhFrame()
{
    // Same TNC2 input as the golden frame in tests/ax25/codec.cpp.
    // The expected unstuffed frame includes FCS bytes e0 f5.
    constexpr char line[] = "W1AW>APRS,W1BC:>On air";
    constexpr uint8_t body[] = {
        0x82, 0xa0, 0xa4, 0xa6, 0x40, 0x40, 0x60, 0xae, 0x62, 0x82, 0xae,
        0x40, 0x40, 0x60, 0xae, 0x62, 0x84, 0x86, 0x40, 0x40, 0x61, 0x03,
        0xf0, 0x3e, 0x4f, 0x6e, 0x20, 0x61, 0x69, 0x72, 0xe0, 0xf5
    };
    // Seven RF1 flags, stuffed HDLC, NRZI, G3RUH, then per-byte reversal.
    constexpr uint8_t wire[] = {
        0x01, 0x0e, 0x91, 0x6f, 0x5f, 0x43, 0x5a, 0x95, 0x2f, 0x4b, 0x0f,
        0xf9, 0xd1, 0x37, 0x55, 0x1d, 0xd5, 0x87, 0x41, 0xe1, 0x17, 0xb0,
        0xfc, 0x06, 0xd5, 0x7a, 0x94, 0x42, 0x5f, 0xd1, 0x8d, 0xf2, 0xe2,
        0xaf, 0xf2, 0x80, 0x09, 0xd0, 0x31, 0xdb, 0x7a, 0x25
    };
    constexpr size_t flags = 7;
    uint8_t raw[sizeof(wire)], temp[sizeof(wire)], packet[sizeof(wire)];
    memset(raw, 0x7e, flags);
    const size_t len = ax25_encode_tnc2(raw + flags, sizeof(raw) - flags, line, sizeof(line) - 1);
    assert(len == 35 && flags + len == sizeof(wire));
    NRZIEncode(raw, temp, sizeof(raw));
    lfsr_scramble(temp, packet, sizeof(raw));
    flipBit(packet, packet, sizeof(packet));
    assert(memcmp(packet, wire, sizeof(wire)) == 0);

    flipBit(packet, temp, sizeof(packet));
    lfsr_descramble(temp, packet, sizeof(packet));
    NRZIDecode(packet, temp, sizeof(packet));
    // TX starts high, RX starts low. Only bit zero of the first flag differs.
    assert(temp[0] == 0x7f);
    assert(memcmp(temp + 1, raw + 1, sizeof(raw) - 1) == 0);

    // Success returns the zero-based input byte index at the FCS residue.
    // Removing initial flags shifts that index without changing the frame.
    for (size_t offset = 0; offset <= flags; ++offset)
    {
        size_t decoded = 0;
        const int index = hdlcDecodeAX25(packet, decoded, temp + offset, sizeof(temp) - offset);
        assert(index == static_cast<int>(40 - offset));
        assert(decoded == sizeof(body) && memcmp(packet, body, decoded) == 0);
    }

    // Flip one address bit without changing the bit stuffing.
    temp[flags + 1] ^= 1;
    size_t decoded = sizeof(body);
    hdlcDecodeAX25(packet, decoded, temp, sizeof(temp));
    assert(decoded == 0);
}

int main()
{
    checkTransforms();
    checkG3ruhFrame();
    puts("Modem bits and G3RUH HDLC frame passed");
}
