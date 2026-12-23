#pragma once

// The chip of the build, for code that reads as one path. Code that needs a symbol which
// only one chip has stays behind the macro of that chip.
namespace fw::chip {

// The first ESP32 has classic Bluetooth; the later chips have BLE only.
#ifdef CONFIG_IDF_TARGET_ESP32
inline constexpr bool esp32 = true;
#else
inline constexpr bool esp32 = false;
#endif

} // namespace fw::chip
