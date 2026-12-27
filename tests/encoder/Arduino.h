#pragma once

#define IRAM_ATTR
#define DRAM_ATTR
constexpr int CHANGE = 3;
using portMUX_TYPE = bool;
constexpr bool portMUX_INITIALIZER_UNLOCKED = false;

void portENTER_CRITICAL(portMUX_TYPE *mux);
void portEXIT_CRITICAL(portMUX_TYPE *mux);
void portENTER_CRITICAL_ISR(portMUX_TYPE *mux);
void portEXIT_CRITICAL_ISR(portMUX_TYPE *mux);
void attachInterrupt(int pin, void (*handler)(), int mode);
int digitalRead(int pin);
