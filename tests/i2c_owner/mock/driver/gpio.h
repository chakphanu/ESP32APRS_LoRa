#pragma once
#include "soc/soc_caps.h"
#define GPIO_IS_VALID_OUTPUT_GPIO(pin) ((pin) >= 0 && (pin) < 34 && (pin) != 24)
