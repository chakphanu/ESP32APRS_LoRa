#pragma once
#include "config.h"
#include "Arduino.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#define uS_TO_S_FACTOR 1000000
#ifdef __XTENSA__
constexpr int STACK_TASK_APRS = 6144, STACK_TASK_NETWORK = 6144;
constexpr int STACK_TASK_SENSOR = 3584, STACK_TASK_APRSPOLL = 3584;
#else
constexpr int STACK_TASK_APRS = 5632, STACK_TASK_NETWORK = 5632;
constexpr int STACK_TASK_SENSOR = 3072, STACK_TASK_APRSPOLL = 2816;
#endif
constexpr int STACK_TASK_SERIAL = 4096;

void taskAPRS(void *);
void taskAPRSPoll(void *);
void taskSerial(void *);
void gnssStartTask();
void defaultConfig(Settings &);
void LED_Status(uint8_t, uint8_t, uint8_t);
