#pragma once

#include "sdkconfig.h"

#define SOC_ADC_RTC_MAX_BITWIDTH 12
#if CONFIG_IDF_TARGET_ESP32
#define SOC_GPIO_PIN_COUNT 40
#define SOC_ADC_PERIPH_NUM 2
#define SOC_ADC_CHANNEL_NUM(unit) ((unit) == 0 ? 8 : 10)
#elif CONFIG_IDF_TARGET_ESP32S3
#define SOC_GPIO_PIN_COUNT 49
#define SOC_ADC_PERIPH_NUM 2
#define SOC_ADC_CHANNEL_NUM(unit) 10
#elif CONFIG_IDF_TARGET_ESP32C3
#define SOC_GPIO_PIN_COUNT 22
#define SOC_ADC_PERIPH_NUM 2
#define SOC_ADC_CHANNEL_NUM(unit) ((unit) == 0 ? 5 : 1)
#elif CONFIG_IDF_TARGET_ESP32C6
#define SOC_GPIO_PIN_COUNT 31
#define SOC_ADC_PERIPH_NUM 1U
#define SOC_ADC_CHANNEL_NUM(unit) 7
#else
#error Unsupported mock target
#endif
