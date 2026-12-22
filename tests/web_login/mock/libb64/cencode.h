#pragma once
#include <cstddef>
#include <cstring>
inline size_t base64_encode_expected_len(size_t length) { return (length + 2) / 3 * 4; }
inline int base64_encode_chars(const char *in, int length, char *out)
{
    static const char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char *at = out;
    for (int i = 0; i < length; i += 3)
    {
        unsigned bits = 0;
        for (int k = 0; k < 3; ++k)
            bits = bits << 8 | (i + k < length ? (unsigned char)in[i + k] : 0);
        for (int k = 0; k < 4; ++k)
            *at++ = i + k > length ? '=' : digits[bits >> (18 - 6 * k) & 63];
    }
    *at = 0;
    return at - out;
}
