/*
  Minimal IP5306 power management IC driver using the approved I2C device.

  The IP5306 shuts the boost converter down when the load current stays below
  its light-load threshold for a while. SYS_CTL0 bit1 keeps the boost output
  enabled, which stops that auto shutdown on boards that draw only a few mA
  while the radio and display are idle.
*/

#ifndef IP5306_H
#define IP5306_H

#include "bus/i2c_device.h"

#define IP5306_I2C_ADDRESS 0x75

#define IP5306_REG_SYS_CTL0 0x00
#define IP5306_REG_SYS_CTL1 0x01
#define IP5306_REG_SYS_CTL2 0x02

// SYS_CTL0 bits
#define IP5306_SYS_CTL0_BUTTON_SHUTDOWN 0x01
#define IP5306_SYS_CTL0_BOOST_OUTPUT_EN 0x02
#define IP5306_SYS_CTL0_POWER_ON_LOAD 0x04
#define IP5306_SYS_CTL0_CHARGER_EN 0x10
#define IP5306_SYS_CTL0_BOOST_EN 0x20

// Bind once during boot, before starting any runtime users.
bool ip5306Begin(fw::bus::I2cDevice device);
bool ip5306IsPresent();
bool ip5306ReadRegister(uint8_t reg, uint8_t &value);
bool ip5306WriteRegister(uint8_t reg, uint8_t value);

// Keep the boost output enabled: 1 = no shutdown when the load current is low
bool ip5306SetBoostOutputEnable(bool en);

#endif
