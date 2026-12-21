#pragma once

#if defined(T_BEAM_S3_1W)
#include <stdint.h>

namespace fw::board {

// Only the sensor worker, or the loop after the worker parks, may use PWM.
bool ensureFanPwm();
bool fanPwmOwned();
bool writeFanPwm(uint8_t dutyPercent);

} // namespace fw::board
#endif
