#pragma once

#include <stdint.h>

constexpr uint8_t ANALOG = 0xC0;
constexpr uint8_t INPUT_PULLUP = 0x05;
constexpr uint8_t HIGH = 1;
constexpr uint8_t LOW = 0;
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
void delay(uint32_t ms);
