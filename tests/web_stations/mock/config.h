#pragma once
#include "radio/chips.h"
struct RadioMock { int mode = RF_MODE_LoRa; };
struct Configuration { RadioMock rf, rf1; };
extern Configuration config;
