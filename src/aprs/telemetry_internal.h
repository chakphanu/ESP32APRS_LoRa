#pragma once

#include "main.h"

// Preserve retained storage in the application.
extern dataTLMType systemTLM;

void sendTelemetry_0(char *raw, bool header);
void sendTelemetry_trk(char *raw, int dly_ms);
void sendTelemetry_igate(char *raw, int dly_ms);
void sendTelemetry_digi(char *raw, int dly_ms);
void getTelemetry_0();
