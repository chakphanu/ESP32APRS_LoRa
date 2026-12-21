#pragma once
#include "Arduino.h"
extern bool mcpPresent;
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
    int rxRemaining = 0;
    int requestFrom(int address, uint8_t length) {
        events.push_back({"wire.request", bus, address, mutex.held, millis()});
        rxRemaining = (mcpPresent && address == 0x68 && bus == 0) ? length : 0;
        return rxRemaining;
    }
    int available() { return rxRemaining; }
    int read() {
        events.push_back({"wire.read", bus, rxRemaining, mutex.held, millis()});
        return rxRemaining > 0 ? --rxRemaining : -1;
    }
    uint32_t getTimeOut() { return 50; }
};
extern TwoWire Wire, Wire1;
