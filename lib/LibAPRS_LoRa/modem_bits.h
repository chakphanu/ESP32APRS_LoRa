#pragma once

#include <stddef.h>
#include <stdint.h>

// One complete frame per call. Input and output can be the same buffer.
// A new frame resets the modem's shift register and initial NRZI level.
void lfsr_scramble(uint8_t *input, uint8_t *output, int length);
void lfsr_descramble(uint8_t *input, uint8_t *output, int length);
void NRZIEncode(uint8_t *input, uint8_t *output, size_t length);
void NRZIDecode(uint8_t *input, uint8_t *output, size_t length);
void flipBit(uint8_t *input, uint8_t *output, size_t length);
