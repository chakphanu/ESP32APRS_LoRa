#pragma once
#include "NimBLEServer.h"
#include <cstdarg>

struct NimBLEDevice
{
    static inline NimBLEServer *server = nullptr;
    static NimBLEServer *getServer() { return server; }
    static NimBLEServer *createServer() { return server; }
};
