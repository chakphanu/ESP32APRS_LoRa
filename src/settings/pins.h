#pragma once

#include <cstdint>
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

// The pins that a setting may name.
namespace fw::settings {

constexpr uint64_t pinRange(int first, int last) { return ((uint64_t{2} << last) - 1) & ~((uint64_t{1} << first) - 1); }

// Without the pins of the flash memory and the PSRAM: a driver on one of them stops the
// program, and again at each new start. Two pins of the flash are free if it uses only two
// data lines, so a board may use them for something else.
#ifdef CONFIG_ESPTOOLPY_FLASHMODE_QIO
constexpr bool fourLines = true;
#else
constexpr bool fourLines = false;
#endif
#ifdef BOARD_HAS_PSRAM
constexpr bool hasPsram = true;
#else
constexpr bool hasPsram = false;
#endif
// The library of a build can use eight lines although the board is built without PSRAM.
#ifdef CONFIG_SPIRAM_MODE_OCT
constexpr bool eightLines = true;
#else
constexpr bool eightLines = false;
#endif
// maybeMemoryPins: the memory needs them in some chips of the same build.
// startPins: their level at the start tells the chip how to start.
constexpr uint64_t pinsIf(bool used, int first, int last) { return used ? pinRange(first, last) : 0; }

#if defined(CONFIG_IDF_TARGET_ESP32C3)
inline constexpr int lastPin = 21;
inline constexpr uint64_t memoryPins = pinRange(14, 17) | pinsIf(fourLines, 12, 13), maybeMemoryPins = 0;
inline constexpr uint64_t startPins = pinRange(2, 2) | pinRange(8, 9);
#elif defined(CONFIG_IDF_TARGET_ESP32C6)
inline constexpr int lastPin = 23;
inline constexpr uint64_t memoryPins = 0, maybeMemoryPins = 0; // They come after the last one.
inline constexpr uint64_t startPins = pinRange(4, 5) | pinRange(8, 9) | pinRange(15, 15);
#elif defined(CONFIG_IDF_TARGET_ESP32S3)
inline constexpr int lastPin = 48;
// 22 to 25 do not exist. 26 selects the PSRAM.
inline constexpr uint64_t memoryPins = pinRange(22, 25) | pinRange(27, 32) | pinsIf(hasPsram || eightLines, 26, 26) |
                                       pinsIf(hasPsram && eightLines, 33, 37);
// The startup uses a PSRAM that it finds, whatever the board is built for.
inline constexpr uint64_t maybeMemoryPins = pinsIf(!hasPsram && eightLines, 33, 37);
inline constexpr uint64_t startPins = pinRange(0, 0) | pinRange(3, 3) | pinRange(45, 46);
#elif defined(CONFIG_IDF_TARGET_ESP32) || !defined(ARDUINO_ARCH_ESP32) // and the tests
inline constexpr int lastPin = 39;
// 24 and 28 to 31 do not exist. A chip with the flash inside, such as the PICO-D4, needs 16
// and 17 for it.
inline constexpr uint64_t memoryPins = pinRange(6, 8) | pinRange(11, 11) | pinsIf(fourLines, 9, 10) |
                                       pinsIf(hasPsram, 16, 17) | pinRange(24, 24) | pinRange(28, 31);
inline constexpr uint64_t maybeMemoryPins = pinsIf(!hasPsram, 16, 17);
// With those of UART0, on which it talks.
inline constexpr uint64_t startPins = pinRange(0, 3) | pinRange(5, 5) | pinRange(12, 12) | pinRange(15, 15);
#else
#error "Which pins does this chip have?"
#endif

inline constexpr uint64_t usablePins = pinRange(0, lastPin) & ~memoryPins;
// What this chip needs of maybeMemoryPins. loadBootConfiguration() finds it out before it
// loads the settings and before other tasks run.
inline uint64_t foundMemoryPins = 0;
inline bool usablePin(int pin) { return pin >= 0 && pin <= lastPin && ((usablePins & ~foundMemoryPins) >> pin & 1); }

} // namespace fw::settings
