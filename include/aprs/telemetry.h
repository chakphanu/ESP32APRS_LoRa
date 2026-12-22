#pragma once

#include <stdint.h>

// Retained sequence counters remain in main.cpp.
extern uint16_t TLM_SEQ;
extern uint16_t IGATE_TLM_SEQ;
extern uint16_t DIGI_TLM_SEQ;

// Call right before a deep sleep. The counters of status start at zero after it, and what
// no report has shown yet stays for the next one.
void keepTelemetryCounts();
