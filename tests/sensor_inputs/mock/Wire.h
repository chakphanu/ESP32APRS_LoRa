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
    int requestFrom(int, uint8_t) { return 0; }
    int available() { return 0; }
};
extern TwoWire Wire, Wire1;
