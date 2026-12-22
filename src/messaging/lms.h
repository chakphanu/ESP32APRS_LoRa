#pragma once

#include <cstddef>
#include <cstdint>

// Verification of LMS hash-based signatures (RFC 8554) with SHA-256/192 and
// W=8 (RFC 9858, NIST SP 800-208), for a single tree of height 5 or 10.
namespace fw::lms {
constexpr size_t hashSize = 24;
constexpr size_t chains = 26; // 24 for the message hash, 2 for its checksum.
constexpr unsigned maxHeight = 10;
constexpr size_t publicKeySize = 48;
constexpr size_t keyIdAt = 8; // In the public key, after the two types.
constexpr size_t keyIdSize = 16;

// The signature without the index and the two type fields. The index is sent
// apart from it, and the public key already fixes both types.
constexpr size_t signatureSize(unsigned height)
{
    return hashSize * (1 + chains + height);
}

// The tree height of a public key, or 0 if this code does not support its type.
unsigned height(const uint8_t key[publicKeySize]);

// signature holds signatureSize(height(key)) bytes and is overwritten.
bool verify(const uint8_t key[publicKeySize], uint32_t index, uint8_t *signature,
            const void *message, size_t messageSize);

// SHA-256 of three pieces, supplied by the platform.
struct Piece
{
    const void *data;
    size_t size;
};
void sha256(const Piece (&pieces)[3], uint8_t out[32]);
} // namespace fw::lms
