#pragma once
#include <atomic>
extern std::atomic<bool> networkIdle;
extern std::atomic<bool> manualWiFi;
void taskNetwork(void *);
