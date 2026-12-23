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
// A driver that takes a UART for itself is in this build. Only the modem stack does.
inline constexpr bool externalUartDriver = pppos;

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
inline constexpr unsigned radios = rf2 ? 2 : 1;

#ifdef SDCARD
inline constexpr bool sdCard = true;
#else
inline constexpr bool sdCard = false;
#endif

#ifdef NO_WIREGUARD
inline constexpr bool vpn = false;
#else
inline constexpr bool vpn = true;
#endif

// PSRAM as platformio.ini declares it for the board.
#ifdef BOARD_HAS_PSRAM
inline constexpr bool psram = true;
#else
inline constexpr bool psram = false;
#endif

// A buoy: another use of one of the boards, see board/profiles/buoy.h.
#ifdef BUOY
inline constexpr bool buoy = true;
#else
inline constexpr bool buoy = false;
#endif

} // namespace fw::feature
