#pragma once

#include <cstdint>
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

// The pins that a setting may name.
namespace fw::settings {

constexpr uint64_t pinRange(int first, int last) { return ((uint64_t{2} << last) - 1) & ~((uint64_t{1} << first) - 1); }

// Without the pins of the flash memory: a driver on one of them stops the program, and
// again at each new start.
#if defined(CONFIG_IDF_TARGET_ESP32C3)
inline constexpr int lastPin = 21;
inline constexpr uint64_t usablePins = pinRange(0, lastPin) & ~pinRange(12, 17);
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
inline constexpr int lastPin = 23;
inline constexpr uint64_t usablePins = pinRange(0, lastPin);
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
inline constexpr int lastPin = 48;
inline constexpr uint64_t usablePins = pinRange(0, lastPin) & ~pinRange(22, 32);
#elif defined(CONFIG_IDF_TARGET_ESP32) || !defined(ARDUINO_ARCH_ESP32) // and the tests
inline constexpr int lastPin = 39;
inline constexpr uint64_t usablePins = pinRange(0, lastPin) & ~pinRange(6, 11) & ~pinRange(24, 24) & ~pinRange(28, 31);
#else
#error "Which pins does this chip have?"
#endif

constexpr bool usablePin(int pin) { return pin >= 0 && pin <= lastPin && (usablePins >> pin & 1); }

} // namespace fw::settings
