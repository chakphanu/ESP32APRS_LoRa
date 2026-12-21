#pragma once

#include <stdint.h>

// T-Beam 1W V1.0, sheets 3 and 4. These are physical connections.
// User settings may select different pins and must be checked separately.
namespace fw::board::tbeam1w {

inline constexpr int8_t radioPower = 40;
inline constexpr int8_t radioLna = 21;
inline constexpr int8_t radioDio1 = 1;
inline constexpr int8_t radioBusy = 38;
inline constexpr int8_t radioReset = 3;
inline constexpr int8_t radioCs = 15;
inline constexpr int8_t radioSck = 13;
inline constexpr int8_t radioMiso = 12;
inline constexpr int8_t radioMosi = 11;
inline constexpr int8_t fanPwm = 41;

} // namespace fw::board::tbeam1w
