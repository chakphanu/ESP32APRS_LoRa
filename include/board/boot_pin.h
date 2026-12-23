#pragma once

#include "core/chip.h"

#ifndef BOOT_PIN
#define BOOT_PIN (fw::chip::xtensa ? 0 : 9)
#endif
