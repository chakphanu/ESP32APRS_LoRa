#pragma once
#include <atomic>
extern std::atomic<bool> networkIdle;
extern std::atomic<bool> manualWiFi;
inline unsigned wifiApplyRequests = 0;
inline void wifiConfigApplyRequest() { ++wifiApplyRequests; }
void taskNetwork(void *);
