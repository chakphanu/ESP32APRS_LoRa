#pragma once

// The chip of the build, for code that reads as one path. Code that needs a symbol which
// only one chip has stays behind the macro of that chip.
// Without it a macro of the chip is unknown to a file that includes nothing of the core
// before this, and two files of one build would disagree. The host tests have no such header.
#if __has_include(<sdkconfig.h>)
#include <sdkconfig.h>
#endif

namespace fw::chip {

// The first ESP32 has classic Bluetooth; the later chips have BLE only.
#ifdef CONFIG_IDF_TARGET_ESP32
inline constexpr bool esp32 = true;
#else
inline constexpr bool esp32 = false;
#endif

// Xtensa chips (ESP32 and S3) have two cores; the RISC-V ones (C3 and C6) have one.
#ifdef __XTENSA__
inline constexpr bool xtensa = true;
#else
inline constexpr bool xtensa = false;
#endif

// The SRAM inside the chip in byte, as its datasheet gives it. 0: not known.
#if defined(CONFIG_IDF_TARGET_ESP32)
inline constexpr unsigned sramBytes = 520 * 1024;
#elif defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32C6)
inline constexpr unsigned sramBytes = 512 * 1024; // Of the C6: without its 16 kB of LP SRAM.
#elif defined(CONFIG_IDF_TARGET_ESP32C3)
inline constexpr unsigned sramBytes = 400 * 1024;
#else
inline constexpr unsigned sramBytes = 0;
#endif

} // namespace fw::chip
