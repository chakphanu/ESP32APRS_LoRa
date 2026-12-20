#pragma once

#include <atomic>
#include <stdint.h>

void taskNetwork(void *pvParameters);
void wifiConfigApplyRequest();

// Runtime-only: set after an EN-pin/power-on reset to force the soft-AP on for
// this boot without changing the saved configuration.
extern bool wifiForceAP;
// WiFi mode used by the driver, including the temporary forced AP.
uint8_t wifiModeEffective();

// Shared with the application loop for WiFi control and task suspension.
extern std::atomic<bool> manualWiFi;
extern std::atomic<bool> networkIdle;
extern unsigned long timerNetwork;
