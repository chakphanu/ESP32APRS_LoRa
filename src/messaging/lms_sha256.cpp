#include "lms.h"

#include <cstring>
#include <mbedtls/sha256.h>

void fw::lms::sha256(const Piece (&pieces)[3], uint8_t out[32])
{
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    int failed = mbedtls_sha256_starts(&context, 0);
    for (const Piece &piece : pieces)
        if (piece.size)
            failed |= mbedtls_sha256_update(&context, static_cast<const uint8_t *>(piece.data), piece.size);
    failed |= mbedtls_sha256_finish(&context, out);
    mbedtls_sha256_free(&context);
    if (failed)
        memset(out, 0, 32); // Equal to no key and no checksum, so nothing is accepted.
}
