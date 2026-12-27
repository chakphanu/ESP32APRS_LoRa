#pragma once
// What NuS.hpp and NuStream.cpp use of NimBLE-Arduino.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace NIMBLE_PROPERTY
{
enum : uint32_t { WRITE = 0x08, NOTIFY = 0x10, WRITE_ENC = 0x1000, WRITE_AUTHEN = 0x2000 };
}
constexpr uint16_t everyPeer = 0xFFFF; // BLE_HS_CONN_HANDLE_NONE

struct NimBLEAttValue
{
    std::string bytes;
    size_t size() const { return bytes.size(); }
    const uint8_t *data() const { return reinterpret_cast<const uint8_t *>(bytes.data()); }
};
struct NimBLEConnInfo
{
    bool encrypted = false, authenticated = false;
    bool isEncrypted() const { return encrypted; }
    bool isAuthenticated() const { return authenticated; }
};
struct NimBLECharacteristicCallbacks;
struct NimBLECharacteristic
{
    uint32_t properties = 0;
    mutable std::vector<std::pair<uint16_t, std::string>> notified; // To whom and what.
    bool full = false; // The stack has no buffer for a notification.
    void setCallbacks(NimBLECharacteristicCallbacks *) {}
    bool notify(const uint8_t *data, size_t size, uint16_t peer = everyPeer) const
    {
        if (!full)
            notified.emplace_back(peer, std::string(reinterpret_cast<const char *>(data), size));
        return !full;
    }
    NimBLEAttValue value; // The host task stores a write here and then calls onWrite().
    bool failCopy = false;
    NimBLEAttValue getValue() const { return failCopy ? NimBLEAttValue{} : value; }
    size_t getLength() const { return value.size(); }
};
struct NimBLEServer;
struct NimBLEService
{
    NimBLEServer *server = nullptr;
    std::deque<NimBLECharacteristic> characteristics; // In the order of their creation.
    NimBLECharacteristic *createCharacteristic(const char *, uint32_t properties)
    {
        characteristics.emplace_back();
        characteristics.back().properties = properties;
        return &characteristics.back();
    }
    void start() {}
    NimBLEServer *getServer() const { return server; }
};
struct NimBLECharacteristicCallbacks
{
    virtual ~NimBLECharacteristicCallbacks() = default;
    virtual void onWrite(NimBLECharacteristic *, NimBLEConnInfo &) {}
    virtual void onSubscribe(NimBLECharacteristic *, NimBLEConnInfo &, uint16_t) {}
};
