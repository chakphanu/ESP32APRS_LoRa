#pragma once

#include "bus/uart.h"

extern unsigned long timerSerial;

void taskSerial(void *pvParameters);

// external: the port of a driver outside the bus, empty without one.
void initUarts(const fw::bus::ExternalUart &external);
