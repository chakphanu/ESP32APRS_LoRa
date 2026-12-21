#pragma once

#include <Arduino.h>
#include "config.h"
#include "row_table.h"
#include <string>

void setupRow(int row, uint8_t port, int address, int seconds);
void initialize(bool reset);
bool sampleRow(int row);
bool sameRuntime(const SensorData &a, const SensorData &b);
bool workerFor(unsigned long duration);
void pulsePin(int pin, int number);

namespace sensor_test {
bool testCpuTemperature(const std::string &test);
bool testGnss(const std::string &test);
bool testLogic(const std::string &test);
bool testPulse(const std::string &test);
}
