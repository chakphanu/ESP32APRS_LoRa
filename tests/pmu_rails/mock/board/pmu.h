#pragma once
#include <Arduino.h>
#include "board/pmu_profile.h"
#include "XPowersAXP2101.tpp"
#undef log_e
extern unsigned errorLogs;
#define log_e(...) (++errorLogs)
extern XPowersAXP2101 PMU;
