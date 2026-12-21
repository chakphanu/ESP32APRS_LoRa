#pragma once

#include <Arduino.h>
#include "config.h"
#include <initializer_list>
#include <string>

// Drive the worker fixture through its normal input and read boundaries.
void setupRow(int row, uint8_t port, int address, int seconds);
void initialize(bool reset);
bool sampleRow(int row);
bool sameRuntime(const SensorData &a, const SensorData &b);
void recoverController(int bus);

namespace sensor_test {

// One expected STOP-terminated HAL operation. Delays are relative to the
// previous transfer. A negative delay leaves scheduling to the worker.
struct Transfer {
    int bus, address;
    std::vector<uint8_t> bytes;
    size_t readLength;
    int delayMs;
    bool ack;
};

inline std::vector<Transfer> expected;
inline size_t completed = 0;
inline void (*afterRelease)(int) = nullptr;

inline void send(int bus, int address, std::initializer_list<uint8_t> bytes,
                 int delayMs = -1, bool ack = true)
{
    expected.push_back({bus, address, bytes, 0, delayMs, ack});
}

inline void receive(int bus, int address, std::initializer_list<uint8_t> bytes,
                    int delayMs, size_t requested = 0)
{
    expected.push_back({bus, address, bytes, requested ? requested : bytes.size(),
                        delayMs, bytes.size() != 0});
}

inline bool complete() { return completed == expected.size(); }
void ahtStartup(int bus);
void ahtSample(int bus);
bool testSht(const std::string &test);
bool testMcp(const std::string &test);
bool testAht(const std::string &test);

} // namespace sensor_test
