#pragma once
#include "Arduino.h"
struct TwoWire {
    int bus;
    Semaphore &mutex;
    bool begin(int sda, int sck, int freq) {
        events.push_back({"wire.begin", bus, 0, mutex.held, millis()});
        events.push_back({"wire.sda", bus, sda, mutex.held, millis()});
        events.push_back({"wire.sck", bus, sck, mutex.held, millis()});
        events.push_back({"wire.freq", bus, freq, mutex.held, millis()});
        ioPoint("wire.begin", bus);
        return true;
    }
    uint32_t getTimeOut() { return 50; }
    // Only the registers of an INA219, drivers.h has them.
    void beginTransmission(uint8_t) {}
    size_t write(const uint8_t *data, size_t size) { pointer = data[0]; return size; }
    uint8_t endTransmission() { return 0; }
    uint8_t requestFrom(uint8_t address, uint8_t size, uint8_t);
    int read() { low = !low; return low ? answer >> 8 : answer & 0xff; }

    uint8_t pointer = 0;
    uint16_t answer = 0;
    bool low = false;
};
extern TwoWire Wire, Wire1;
