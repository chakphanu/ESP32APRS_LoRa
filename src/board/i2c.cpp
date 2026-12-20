#include <Arduino.h>
#include <Wire.h>
#include "board/i2c.h"
#include "config.h"

#ifdef IP5306
#include "ip5306.h"
#endif

void initPrimaryI2c()
{
    // I2C0 is the board bus shared by the OLED and the IP5306 PMU. Start it as
    // soon as the pins are known so both devices use the same bus instance.
#ifdef IP5306
    // The IP5306 is wired to I2C0, so the bus has to be enabled
    config.i2c_enable = true;
#endif
#ifdef OLED
    if (config.oled_enable)
    {
        config.i2c_enable = true; // OLED cannot work without I2C0
    }
#endif
    if (config.i2c_enable)
    {
        Wire.begin(config.i2c_sda_pin, config.i2c_sck_pin, config.i2c_freq);
    }

#ifdef IP5306
    // Writing SYS_CTL0 bit1 keeps the boost output enabled, so the IP5306 does
    // not cut the power when the board current drops below the light-load
    // shutdown threshold.
    ip5306Begin(Wire);
#endif
}

void initSecondaryI2c()
{
#if SOC_I2C_NUM > 1
    if (config.i2c1_enable)
    {
        Wire1.begin(config.i2c1_sda_pin, config.i2c1_sck_pin, config.i2c1_freq);
    }
#endif
}
