#include "lms.h"

#include <cstring>

namespace fw::lms {
namespace {
constexpr uint8_t typeOts = 8; // LMOTS_SHA256_N24_W8
constexpr uint8_t typeH5 = 0x0a, typeH10 = 0x0b;
constexpr uint8_t tagPublic = 0x80, tagMessage = 0x81, tagLeaf = 0x82, tagNode = 0x83;
constexpr size_t idSize = 16, prefixSize = idSize + 6;

void put32(uint8_t *out, uint32_t value)
{
    for (int i = 3; i >= 0; --i, value >>= 8)
        out[i] = static_cast<uint8_t>(value);
}

// The start of every hash input: the key identifier, a number and a tag.
void putPrefix(uint8_t *out, const uint8_t *id, uint32_t number, uint8_t tag)
{
    memcpy(out, id, idSize);
    put32(out + idSize, number);
    out[idSize + 4] = out[idSize + 5] = tag;
}

void hash(uint8_t *out, const void *a, size_t aSize, const void *b = nullptr, size_t bSize = 0,
          const void *c = nullptr, size_t cSize = 0)
{
    uint8_t full[32];
    sha256({{a, aSize}, {b, bSize}, {c, cSize}}, full);
    memcpy(out, full, hashSize);
}
} // namespace

unsigned height(const uint8_t key[publicKeySize])
{
    static constexpr uint8_t zeros[3] = {};
    if (memcmp(key, zeros, 3) || memcmp(key + 4, zeros, 3) || key[7] != typeOts)
        return 0;
    return key[3] == typeH5 ? 5 : key[3] == typeH10 ? 10 : 0;
}

bool verify(const uint8_t key[publicKeySize], uint32_t index, uint8_t *signature,
            const void *message, size_t messageSize)
{
    const unsigned levels = height(key);
    if (!levels || index >> levels)
        return false;
    const uint8_t *const id = key + 8, *const root = id + idSize;
    uint8_t *const ends = signature + hashSize;
    const uint8_t *path = ends + chains * hashSize;

    uint8_t prefix[prefixSize];
    putPrefix(prefix, id, index, tagMessage);
    uint8_t steps[chains];
    hash(steps, prefix, prefixSize, signature, hashSize, message, messageSize);
    unsigned checksum = 0;
    for (size_t i = 0; i < hashSize; ++i)
        checksum += 255 - steps[i];
    steps[hashSize] = static_cast<uint8_t>(checksum >> 8);
    steps[hashSize + 1] = static_cast<uint8_t>(checksum);

    // Walk every chain to its end. The input is id, index, chain, step, value.
    uint8_t link[idSize + 4 + 2 + 1 + hashSize];
    putPrefix(link, id, index, 0);
    uint8_t *const step = link + idSize + 6, *const value = step + 1;
    for (size_t i = 0; i < chains; ++i)
    {
        link[idSize + 5] = static_cast<uint8_t>(i);
        memcpy(value, ends + i * hashSize, hashSize);
        for (unsigned j = steps[i]; j < 255; ++j)
        {
            *step = static_cast<uint8_t>(j);
            hash(value, link, sizeof(link));
        }
        memcpy(ends + i * hashSize, value, hashSize);
    }

    uint8_t node[hashSize];
    putPrefix(prefix, id, index, tagPublic);
    hash(node, prefix, prefixSize, ends, chains * hashSize);
    uint32_t number = (1u << levels) + index;
    putPrefix(prefix, id, number, tagLeaf);
    hash(node, prefix, prefixSize, node, hashSize);
    for (; number > 1; path += hashSize)
    {
        const bool right = number & 1;
        number >>= 1;
        putPrefix(prefix, id, number, tagNode);
        hash(node, prefix, prefixSize, right ? path : node, hashSize, right ? node : path, hashSize);
    }
    return !memcmp(node, root, hashSize); // Both are public, so timing tells nothing.
}
} // namespace fw::lms
