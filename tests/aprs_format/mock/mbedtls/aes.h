#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Not AES: an invertible block function in real CBC mode. Like mbedtls, it
// accepts the same buffer for input and output.
#define MBEDTLS_AES_ENCRYPT 1
#define MBEDTLS_AES_DECRYPT 0
struct mbedtls_aes_context { uint8_t key[16]; };
inline void mbedtls_aes_init(mbedtls_aes_context *aes) { *aes = {}; }
inline void mbedtls_aes_free(mbedtls_aes_context *) {}
inline int mbedtls_aes_setkey_enc(mbedtls_aes_context *aes, const uint8_t *key, unsigned bits)
{
    if (bits != 128)
        return -1;
    memcpy(aes->key, key, 16);
    return 0;
}
inline int mbedtls_aes_setkey_dec(mbedtls_aes_context *aes, const uint8_t *key, unsigned bits)
{
    return mbedtls_aes_setkey_enc(aes, key, bits);
}
inline int mbedtls_aes_crypt_cbc(mbedtls_aes_context *aes, int mode, size_t length, uint8_t iv[16],
                                 const uint8_t *in, uint8_t *out)
{
    if (length % 16)
        return -1;
    for (; length; length -= 16, in += 16, out += 16)
    {
        uint8_t block[16];
        memcpy(block, in, 16);
        if (mode == MBEDTLS_AES_ENCRYPT)
        {
            for (int i = 0; i < 16; ++i)
                out[(i + 5) % 16] = uint8_t((block[i] ^ iv[i]) + aes->key[i]);
            memcpy(iv, out, 16);
        }
        else
        {
            for (int i = 0; i < 16; ++i)
                out[i] = uint8_t(block[(i + 5) % 16] - aes->key[i]) ^ iv[i];
            memcpy(iv, block, 16);
        }
    }
    return 0;
}
