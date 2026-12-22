// SHA-256 (FIPS 180-4) for the host. The firmware uses mbedtls instead.
#include "lms.h"
#include <cstring>

static uint32_t rotate(uint32_t x, int n) { return x >> n | x << (32 - n); }

static void block(uint32_t (&state)[8], const uint8_t *in)
{
    static uint32_t k[64];
    if (!k[0])
    {
        // Fraction bits of the cube roots of the first 64 primes.
        for (unsigned prime = 2, count = 0; count < 64; ++prime)
        {
            bool isPrime = true;
            for (unsigned d = 2; d * d <= prime; ++d)
                isPrime = isPrime && prime % d;
            if (!isPrime)
                continue;
            unsigned __int128 low = 0, high = static_cast<unsigned __int128>(1) << 36;
            while (high - low > 1)
            {
                const unsigned __int128 mid = (low + high) / 2;
                (mid * mid * mid <= static_cast<unsigned __int128>(prime) << 96 ? low : high) = mid;
            }
            k[count++] = static_cast<uint32_t>(low);
        }
    }
    uint32_t w[64], v[8];
    for (int i = 0; i < 16; ++i)
        w[i] = uint32_t{in[4 * i]} << 24 | in[4 * i + 1] << 16 | in[4 * i + 2] << 8 | in[4 * i + 3];
    for (int i = 16; i < 64; ++i)
        w[i] = w[i - 16] + w[i - 7] + (rotate(w[i - 15], 7) ^ rotate(w[i - 15], 18) ^ w[i - 15] >> 3) +
               (rotate(w[i - 2], 17) ^ rotate(w[i - 2], 19) ^ w[i - 2] >> 10);
    memcpy(v, state, sizeof(v));
    for (int i = 0; i < 64; ++i)
    {
        const uint32_t a = v[7] + (rotate(v[4], 6) ^ rotate(v[4], 11) ^ rotate(v[4], 25)) +
                           ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
        const uint32_t b = (rotate(v[0], 2) ^ rotate(v[0], 13) ^ rotate(v[0], 22)) +
                           ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
        memmove(v + 1, v, 7 * sizeof(v[0]));
        v[4] += a;
        v[0] = a + b;
    }
    for (int i = 0; i < 8; ++i)
        state[i] += v[i];
}

unsigned long hashes;

void fw::lms::sha256(const Piece (&pieces)[3], uint8_t out[32])
{
    ++hashes;
    uint32_t state[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    uint8_t buffer[64];
    uint64_t total = 0;
    const auto add = [&](uint8_t byte) {
        buffer[total++ % 64] = byte;
        if (total % 64 == 0)
            block(state, buffer);
    };
    for (const Piece &piece : pieces)
        for (size_t i = 0; i < piece.size; ++i)
            add(static_cast<const uint8_t *>(piece.data)[i]);
    const uint64_t bits = total * 8;
    add(0x80);
    while (total % 64 != 56)
        add(0);
    for (int shift = 56; shift >= 0; shift -= 8)
        add(static_cast<uint8_t>(bits >> shift));
    for (int i = 0; i < 32; ++i)
        out[i] = static_cast<uint8_t>(state[i / 4] >> (24 - i % 4 * 8));
}
