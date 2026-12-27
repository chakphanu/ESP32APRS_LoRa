#pragma once
#include "NimBLECharacteristic.h"
#include <map>

struct NimBLEAdvertising
{
    void addServiceUUID(const char *) {}
    bool isAdvertising() const { return false; }
};
struct NimBLEServer
{
    NimBLEService service;
    bool created = false;
    std::map<uint16_t, NimBLEConnInfo> peers;
    NimBLEService *createService(const char *)
    {
        created = true;
        service.server = this;
        return &service;
    }
    NimBLEService *getServiceByUUID(const char *) { return created ? &service : nullptr; }
    void removeService(NimBLEService *, bool) { created = false; }
    NimBLEAdvertising *getAdvertising()
    {
        static NimBLEAdvertising one;
        return &one;
    }
    void advertiseOnDisconnect(bool) {}
    unsigned attempts = 0, registrations = 0;
    bool registerOk = true;
    bool start()
    {
        ++registrations;
        return registerOk;
    }
    bool advertiseOk = true;
    bool startAdvertising()
    {
        ++attempts;
        return advertiseOk;
    }
    void disconnect(uint16_t peer) { peers.erase(peer); }
    std::vector<uint16_t> getPeerDevices() const
    {
        std::vector<uint16_t> all;
        for (const auto &peer : peers)
            all.push_back(peer.first);
        return all;
    }
    NimBLEConnInfo getPeerInfoByHandle(uint16_t handle) const { return peers.at(handle); }
};
