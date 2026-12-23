#pragma once

// The parts that platformio.ini switches on per env, for code that reads as one path.
namespace fw::feature {

#ifdef MQTT
inline constexpr bool mqtt = true;
#else
inline constexpr bool mqtt = false;
#endif

#ifdef LOG_FILE
inline constexpr bool logFile = true;
#else
inline constexpr bool logFile = false;
#endif

#ifdef PPPOS
inline constexpr bool pppos = true;
#else
inline constexpr bool pppos = false;
#endif

#ifdef BLUETOOTH
inline constexpr bool bluetooth = true;
#else
inline constexpr bool bluetooth = false;
#endif

#ifdef RF2
inline constexpr bool rf2 = true;
#else
inline constexpr bool rf2 = false;
#endif

} // namespace fw::feature
