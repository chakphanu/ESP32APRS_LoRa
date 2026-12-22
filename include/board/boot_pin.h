#pragma once

#ifndef BOOT_PIN
#ifdef __XTENSA__
#define BOOT_PIN 0
#else
#define BOOT_PIN 9
#endif
#endif

#ifdef NAWS4
namespace fw::board {
inline constexpr int naws4PmuRecoveryPin = 3; // Also in its profile. This one goes when power.cpp uses that.
}
#endif
