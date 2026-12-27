#pragma once
#include <cstdint>
extern "C" int crypto_scalarmult_curve25519_base(uint8_t *out, const uint8_t *scalar);
