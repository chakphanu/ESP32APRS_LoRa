#pragma once

#include "main.h"

// Preserve retained storage in the application.
extern dataTLMType systemTLM;

void sendTelemetry_0_metadata();
void sendTelemetry_0_data();
void sendTelemetry_trk(char *raw, int dly_ms);
void sendTelemetry_igate(char *raw, int dly_ms);
void sendTelemetry_digi(char *raw, int dly_ms);
void getTelemetry_0();
