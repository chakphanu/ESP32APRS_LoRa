#pragma once

// As include/board/rtc.h: without the chip there is nothing to copy to.
namespace fw::board {

#if FW_HAS_PCF85063
bool keepTime();
#else
inline bool keepTime() { return false; }
#endif

} // namespace fw::board
