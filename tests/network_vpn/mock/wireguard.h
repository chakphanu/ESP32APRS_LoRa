#pragma once
#include <cstddef>
#include <cstdint>
extern "C" bool wireguard_base64_decode(const char *text, uint8_t *out, size_t *length);
extern "C" bool wireguard_base64_encode(const uint8_t *in, size_t inlen, char *out, size_t *length);
