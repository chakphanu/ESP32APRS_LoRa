#pragma once
#include <stdint.h>

// As esp32-hal.h: the header of the project must come after this one.
static const uint8_t BOOT_PIN = 0;
#define BOOT_PIN BOOT_PIN

#define ARDUINO_ISR_ATTR
#define log_e(...) ((void)0)
constexpr int RISING = 1, INPUT_PULLUP = 0;

void attachInterrupt(uint8_t pin, void (*handler)(), int mode);
void detachInterrupt(uint8_t pin);
