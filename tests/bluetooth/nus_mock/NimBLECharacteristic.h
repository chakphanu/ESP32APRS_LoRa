#pragma once
// What NuS.hpp and NuStream.cpp use of NimBLE-Arduino.
#include <cstddef>
#include <cstdint>
#include <string>

struct NimBLEAttValue
{
    std::string bytes;
    size_t size() const { return bytes.size(); }
    const uint8_t *data() const { return reinterpret_cast<const uint8_t *>(bytes.data()); }
};
struct NimBLEConnInfo
{
};
struct NimBLECharacteristic
{
    NimBLEAttValue value; // The host task stores a write here and then calls onWrite().
    NimBLEAttValue getValue() const { return value; }
    size_t getLength() const { return value.size(); }
};
struct NimBLEService
{
};
struct NimBLECharacteristicCallbacks
{
    virtual ~NimBLECharacteristicCallbacks() = default;
    virtual void onWrite(NimBLECharacteristic *, NimBLEConnInfo &) {}
    virtual void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t) {}
};
