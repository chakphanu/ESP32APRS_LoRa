#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
// Some hash, not MD5: the test makes the login of the browser with the same one.
struct mbedtls_md5_context { uint64_t one, two; };
inline void mbedtls_md5_init(mbedtls_md5_context *) {}
inline void mbedtls_md5_starts(mbedtls_md5_context *context) { *context = {14695981039346656037u, 1099511628211u}; }
inline void mbedtls_md5_update(mbedtls_md5_context *context, const uint8_t *data, size_t length)
{
    for (size_t i = 0; i < length; ++i)
    {
        context->one = (context->one ^ data[i]) * 1099511628211u;
        context->two = (context->two + data[i]) * 6364136223846793005u + 1;
    }
}
inline void mbedtls_md5_finish(mbedtls_md5_context *context, uint8_t *out) { std::memcpy(out, context, 16); }
