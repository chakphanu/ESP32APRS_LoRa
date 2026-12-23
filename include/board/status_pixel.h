#pragma once

#include "board/profile.h"

// The pixel that shows the state: the one a flag of the env adds, or that of the profile.
namespace fw::board {
#ifdef STRIP_PIN
inline constexpr Pixels statusPixel = {STRIP_PIN};
#else
inline constexpr Pixels statusPixel = profile.pixels;
#endif
} // namespace fw::board
