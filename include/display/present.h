#pragma once

// The kind of display is chosen by the flags of the build: OLED, with SSD1306_72x40 for the
// small panel, or ST7735_160x80. Only this header and the drivers read those flags.
// FW_HAS_DISPLAY is 1 with a display, for the files that are empty without one.
#if defined(OLED) || defined(ST7735_160x80)
#define FW_HAS_DISPLAY 1
#else
#define FW_HAS_DISPLAY 0
#endif

#include <stdint.h>

// The same inside a function: if constexpr (fw::display::present) costs nothing without one.
namespace fw::display {

enum class PanelKind : uint8_t { None, Oled, SmallOled, Colour };
#if defined(OLED) && defined(SSD1306_72x40)
inline constexpr PanelKind panelKind = PanelKind::SmallOled;
#elif defined(OLED)
inline constexpr PanelKind panelKind = PanelKind::Oled;
#elif defined(ST7735_160x80)
inline constexpr PanelKind panelKind = PanelKind::Colour;
#else
inline constexpr PanelKind panelKind = PanelKind::None;
#endif

inline constexpr bool present = panelKind != PanelKind::None;
inline constexpr bool oled = panelKind == PanelKind::Oled || panelKind == PanelKind::SmallOled;
// A panel in colour, with a backlight that can be dimmed.
inline constexpr bool st7735 = panelKind == PanelKind::Colour;

// A variant of the colour panel with other registers for its colours.
#ifdef NV3022B3
inline constexpr bool nv3022b3 = true;
#else
inline constexpr bool nv3022b3 = false;
#endif

} // namespace fw::display
