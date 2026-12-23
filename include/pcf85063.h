/*
  Minimal PCF85063 / PCF85063A RTC driver using the approved I2C device.
  The RTC always holds UTC (seconds since 1970); conversion to local time is
  left to the caller / the ESP32 system clock.
*/

#pragma once

#include "board/profile.h"
#include "bus/i2c_device.h"
#include <time.h>

#define PCF85063_I2C_ADDRESS 0x51

// Sets the system clock from the chip, if it has the time. Binds it, so once during boot.
void restoreRtcClock();

// Bind once during boot, before starting any runtime users.
bool pcf85063Begin(fw::bus::I2cDevice device);
bool pcf85063ReadTime(time_t &utc);
bool pcf85063WriteTime(time_t utc);

// Copy RTC -> system clock (settimeofday) and TimeLib
bool pcf85063LoadSystemTime();
// Copy system clock (UTC) -> RTC. A board without the chip has nothing to copy to.
#if FW_HAS_PCF85063
bool pcf85063SaveSystemTime();
#else
inline bool pcf85063SaveSystemTime() { return false; }
#endif
