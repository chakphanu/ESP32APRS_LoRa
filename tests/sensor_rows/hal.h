#pragma once

#include <Arduino.h>
#include "drivers.h"
#include "../../src/sensors/devices.h"
#include "../../src/sensors/row_table.h"

extern ModbusMaster modbus;
extern bool modbusActive;
extern unsigned clockReads;
extern bool advancingClock;
extern void (*clockHook)();

void makeReady(fw::sensor::SensorCore &core, const SensorInputs &inputs, uint16_t enabled);
