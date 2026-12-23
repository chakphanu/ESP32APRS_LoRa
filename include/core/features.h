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

} // namespace fw::feature
