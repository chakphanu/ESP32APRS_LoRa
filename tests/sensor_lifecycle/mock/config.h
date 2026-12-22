#pragma once
#include "../../../src/sensors/inputs.h"
struct Configuration : SensorInputs
{
    bool oled_enable;
};
extern Configuration config;
