#pragma once

// The kind of display is chosen by the flags of the build: OLED or ST7735_160x80.
// FW_HAS_DISPLAY is 1 with either of them.
#if defined(OLED) || defined(ST7735_160x80)
#define FW_HAS_DISPLAY 1
#else
#define FW_HAS_DISPLAY 0
#endif

// The same inside a function: if constexpr (fw::display::present) costs nothing without one.
namespace fw::display {
inline constexpr bool present = FW_HAS_DISPLAY;
#ifdef OLED
inline constexpr bool oled = true;
#else
inline constexpr bool oled = false;
#endif
} // namespace fw::display
