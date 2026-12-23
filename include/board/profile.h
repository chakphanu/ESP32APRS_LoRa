#pragma once

// The board of this build: fw::board::profile, and FW_HAS_... where a part needs a library or
// code of its own. custom_board of an env in platformio.ini names a header of
// include/board/profiles, the build passes it as FW_BOARD, and only this header reads it.
// README.md tells how to add one. The library of the radio includes this without the path of
// include/, so the headers of the profiles name each other from where they are.
#include "../core/features.h"
#include "profile_types.h"

#ifndef FW_BOARD
#error "No board: set custom_board of the env to a header of include/board/profiles, or to own_board."
#endif
#define FW_STRING_OF(text) #text
#define FW_STRING(text) FW_STRING_OF(text)
#include FW_STRING(profiles/FW_BOARD.h)

#ifdef BUOY // Together with one of the boards.
#include "profiles/buoy.h"
#endif

// Where code asks in C++ and not with #if.
#ifndef FW_HAS_AXP2101
#define FW_HAS_AXP2101 0
#endif
#ifndef FW_HAS_IP5306
#define FW_HAS_IP5306 0
#endif

namespace fw::board {

#ifdef BUOY
inline constexpr Profile profile = asBuoy(ownProfile);
#else
inline constexpr const Profile &profile = ownProfile;
#endif

// The bus of the PMU, without pins on a board that has none.
inline constexpr I2c pmuI2c = profile.pmu.bus < 0 ? I2c{} : profile.pmu.bus == 0 ? profile.i2c : profile.i2c1;

inline constexpr bool hasIp5306 = FW_HAS_IP5306;
inline constexpr bool hasFan = profile.fan.pwm >= 0;
inline constexpr bool hasEncoder = profile.encoder.a >= 0;

} // namespace fw::board
