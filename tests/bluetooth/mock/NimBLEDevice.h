#pragma once
#include <string>
#include <vector>
#include <cstdint>
#define BLE_ATT_ATTR_MAX_LEN 512
#define BLE_HS_IO_DISPLAY_ONLY 0
struct NimBLEConnInfo
{
    uint16_t handle;
    uint16_t getConnHandle() const { return handle; }
};
struct NimBLEServer;
struct NimBLEServerCallbacks
{
    virtual ~NimBLEServerCallbacks() = default;
    virtual void onConnect(NimBLEServer *, NimBLEConnInfo &) {}
};
struct NimBLEServer
{
    std::vector<uint16_t> mtus;
    std::vector<bool> paired; // With an authenticated link. Peers without an entry have none.
    NimBLEServerCallbacks *callbacks = nullptr;
    void setCallbacks(NimBLEServerCallbacks *next, bool) { callbacks = next; }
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
    // The name moves only when the scan response is on before it is set.
    bool scanResponse = false;
    std::string name;
    void enableScanResponse(bool on) { scanResponse = on; }
    void setName(const char *) { name = scanResponse ? "in the scan response" : "in the advertisement"; }
};
struct NimBLEDevice
{
    static inline NimBLEServer *server = nullptr;
    static NimBLEServer *getServer() { return server; }
    static NimBLEServer *createServer()
    {
        static NimBLEServer one;
        return server ? server : (server = &one);
    }
    static inline std::vector<uint16_t> securityAsked;
    static bool startSecurity(uint16_t peer)
    {
        securityAsked.push_back(peer);
        return true;
    }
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
