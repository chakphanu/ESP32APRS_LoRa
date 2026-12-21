#include "ModemBits.hpp"

static inline int G3RUHScramble(uint32_t in, uint32_t *state)
{
    int out;
    out = ((*state >> 16) ^ (*state >> 11) ^ in) & 1;
    *state = (*state << 1) | (out & 1);
    return (out);
}

static inline int G3RUHDescramble(uint32_t in, uint32_t *state)
{
    int out;
    out = ((*state >> 16) ^ (*state >> 11) ^ in) & 1;
    *state = (*state << 1) | (in & 1);
    return (out);
}

void lfsr_scramble(uint8_t *inputArray, uint8_t *outputArray, int length)
{
    // Polynomial for 17-bit LFSR: x^17 + x^12 + 1
    uint32_t lfsr = 0xFFFFFFFF;

    for (int i = 0; i < length; i++)
    {
        uint8_t scrambledByte = 0;
        for (int bit = 0; bit < 8; bit++)
        {
            int inputBit = (inputArray[i] >> bit) & 0x01;

            uint8_t scrambledBit = (uint8_t)G3RUHScramble(inputBit, &lfsr) & 0x1;
            scrambledByte |= (scrambledBit << bit);
        }
        outputArray[i] = scrambledByte;
    }
}

void lfsr_descramble(uint8_t *inputArray, uint8_t *outputArray, int length)
{
    // Polynomial for 17-bit LFSR: x^17 + x^12 + 1
    uint32_t lfsr = 0xFFFFFFFF;
    for (int i = 0; i < length; i++)
    {
        uint8_t scrambledByte = 0;
        for (int bit = 0; bit < 8; bit++)
        {
            int inputBit = (inputArray[i] >> bit) & 0x01;

            uint8_t scrambledBit = (uint8_t)G3RUHDescramble(inputBit, &lfsr) & 0x1;
            scrambledByte |= (scrambledBit << bit);
        }
        outputArray[i] = scrambledByte;
    }
}

// Non-Return-to-Zero Inverted (NRZI) encoding:
// 0 causes a state transition and 1 does not.
void NRZIEncode(uint8_t *input_bytes, uint8_t *output_bytes, size_t length)
{
    bool state = true;
    for (size_t i = 0; i < length; i++)
    {
        uint8_t input_byte = input_bytes[i];
        output_bytes[i] = 0;

        for (int j = 0; j < 8; j++)
        {
            bool current_bit = (input_byte >> j) & 1;
            if (!current_bit)
                state = !state;

            if (state)
            {
                output_bytes[i] |= (1 << j);
            }
        }
    }
}

// Non-Return-to-Zero Inverted (NRZI) decoding.
void NRZIDecode(uint8_t *input_bytes, uint8_t *output_bytes, size_t length)
{
    bool previous_bit = false; // Initial state
    for (size_t i = 0; i < length; i++)
    {
        uint8_t input_byte = input_bytes[i];
        output_bytes[i] = 0;

        for (int j = 0; j < 8; j++)
        {
            bool current_bit = (input_byte >> j) & 1;
            if (current_bit == previous_bit)
            {
                output_bytes[i] |= (1 << j);
            }
            previous_bit = current_bit;
        }
    }
}

void flipBit(uint8_t *input_bytes, uint8_t *output_bytes, size_t len)
{
    for (size_t i = 0; i < len; i++)
    {
        uint8_t input_byte = input_bytes[i];
        uint8_t output_byte = 0;
        for (int j = 7; j >= 0; j--)
        {
            bool current_bit = (input_byte >> j) & 1;
            if (current_bit)
            {
                output_byte |= (0x80 >> j);
            }
        }
        output_bytes[i] = output_byte;
    }
}
