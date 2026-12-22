#pragma once

#include <cstddef>
#include <cstdint>

// Standard base64 with the mbedtls contract: encoding needs room for a NUL,
// and a short output reports the required size.
#define MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL -0x002A
#define MBEDTLS_ERR_BASE64_INVALID_CHARACTER -0x002C
inline int mbedtls_base64_encode(uint8_t *out, size_t capacity, size_t *used, const uint8_t *in, size_t length)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const size_t need = (length + 2) / 3 * 4;
    if (capacity < need + 1)
    {
        *used = need + 1;
        return MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL;
    }
    size_t n = 0;
    for (size_t i = 0; i < length; i += 3)
    {
        const size_t left = length - i;
        const uint32_t v = in[i] << 16 | (left > 1 ? in[i + 1] << 8 : 0) | (left > 2 ? in[i + 2] : 0);
        out[n++] = digits[v >> 18];
        out[n++] = digits[v >> 12 & 63];
        out[n++] = left > 1 ? digits[v >> 6 & 63] : '=';
        out[n++] = left > 2 ? digits[v & 63] : '=';
    }
    out[n] = 0;
    *used = n;
    return 0;
}
inline int mbedtls_base64_decode(uint8_t *out, size_t capacity, size_t *used, const uint8_t *in, size_t length)
{
    size_t digits = 0, padding = 0;
    for (size_t i = 0; i < length; ++i)
    {
        const uint8_t c = in[i];
        if (c == '=')
        {
            if (++padding > 2)
                return MBEDTLS_ERR_BASE64_INVALID_CHARACTER;
        }
        else if (padding || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                              (c >= '0' && c <= '9') || c == '+' || c == '/'))
            return MBEDTLS_ERR_BASE64_INVALID_CHARACTER;
        ++digits;
    }
    if (!digits)
    {
        *used = 0;
        return 0;
    }
    if (digits % 4)
        return MBEDTLS_ERR_BASE64_INVALID_CHARACTER;
    const size_t need = digits / 4 * 3 - padding;
    if (!out || capacity < need)
    {
        *used = need;
        return MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL;
    }
    size_t n = 0;
    for (size_t i = 0; i < length; i += 4)
    {
        uint32_t v = 0;
        for (int j = 0; j < 4; ++j)
        {
            const uint8_t c = in[i + j];
            v = v << 6 | uint32_t(c >= 'A' && c <= 'Z'   ? c - 'A'
                                  : c >= 'a' && c <= 'z' ? c - 'a' + 26
                                  : c >= '0' && c <= '9' ? c - '0' + 52
                                  : c == '+'             ? 62
                                  : c == '/'             ? 63
                                                         : 0);
        }
        for (int j = 0; j < 3 && n < need; ++j)
            out[n++] = uint8_t(v >> (16 - 8 * j));
    }
    *used = need;
    return 0;
}
