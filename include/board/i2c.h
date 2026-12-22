#pragma once

#include "board/profile.h"
#include "bus/i2c_device.h"

void initPrimaryI2c();
void initSecondaryI2c();

namespace fw::board {

// Whether bus 0 runs. The IP5306 or a display that is on needs it, whatever the setting is.
constexpr bool primaryI2cEnabled([[maybe_unused]] bool setting, [[maybe_unused]] bool displayOn)
{
#if FW_HAS_IP5306
    return true;
#elif defined OLED
    return setting || displayOn;
#else
    return setting;
#endif
}

// The OLED uses the approved primary bus selected at boot. Later settings
// changes do not move the display to a different physical bus.
bus::I2cDevice displayDevice(int address);

} // namespace fw::board
