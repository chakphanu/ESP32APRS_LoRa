#pragma once
#include <vector>
#include <cstdint>
#define BLE_ATT_ATTR_MAX_LEN 512
#define BLE_HS_IO_DISPLAY_ONLY 0
struct NimBLEServer
{
    std::vector<uint16_t> mtus;
    std::vector<uint16_t> getPeerDevices() const
    {
        std::vector<uint16_t> all;
        for (size_t i = 0; i < mtus.size(); ++i)
            all.push_back(i);
        return all;
    }
    uint16_t getPeerMTU(uint16_t peer) const { return mtus[peer]; }
};
struct NimBLEAdvertising
{
    void setName(const char *) {}
};
struct NimBLEDevice
{
    static inline NimBLEServer *server = nullptr;
    static NimBLEServer *getServer() { return server; }
    static NimBLEAdvertising *getAdvertising()
    {
        static NimBLEAdvertising one;
        return &one;
    }
    static void init(const char *) {}
    static void setSecurityAuth(bool, bool, bool) {}
    static void setSecurityPasskey(uint32_t) {}
    static void setSecurityIOCap(uint8_t) {}
};
