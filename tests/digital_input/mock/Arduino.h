#pragma once
#include <stdint.h>

#if CONFIG_FREERTOS_UNICORE
#define SOC_GPIO_PIN_COUNT 22
#define SOC_GPIO_VALID_GPIO_MASK ((1ULL << SOC_GPIO_PIN_COUNT) - 1)
#else
#define SOC_GPIO_PIN_COUNT 49
#define SOC_GPIO_VALID_GPIO_MASK (((1ULL << SOC_GPIO_PIN_COUNT) - 1) & ~(15ULL << 22))
#endif
#define INPUT 1
#if MOCK_IDF_VERSION == 50302
#define ARDUINO_ISR_FLAG 0
#elif MOCK_IDF_VERSION == 50502
#define ARDUINO_ISR_FLAG 1024
#else
#error Unsupported mock profile
#endif

void pinMode(uint8_t pin, uint8_t mode);
