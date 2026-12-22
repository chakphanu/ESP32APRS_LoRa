#pragma once
#include "config.h"
#include <Arduino.h>
#include <string>

using TickType_t = uint32_t;
constexpr TickType_t portTICK_PERIOD_MS = 1;
void vTaskDelay(TickType_t ticks);
void taskAPRSPoll(void *);
extern Configuration config;
#define log_e(...) ((void)0)
