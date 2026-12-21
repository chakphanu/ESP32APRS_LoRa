#pragma once

#include <stdint.h>

#ifdef NAWS4
bool setupPower();
#elif defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
void setupPower();
#endif

void PowerOn();
void PowerOff();

struct PowerControl
{
    int8_t gpio;
    bool active;
};

// Continue a checked NAWS4 rail restoration from the first unfinished step.
// The caller owns nextRail and resets it before each new restoration. I2C
// operations can wait for the bus, so call without a radio guard.
bool RestoreBoardRails(uint8_t &nextRail);
// Only the power control GPIO and status are changed here.
void PowerOnGPIO(const PowerControl &control);
void PowerOnDisplay(uint8_t brightness);
void PowerOff(const PowerControl &control);
