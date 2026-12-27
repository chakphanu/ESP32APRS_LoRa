#pragma once
#include <string>
#include <vector>
#include <cstdint>
#ifndef log_w
#define log_w(...) ((void)0)
#endif
#define BLE_ATT_ATTR_MAX_LEN 512
#define BLE_HS_IO_DISPLAY_ONLY 0
#define BLE_HS_IO_NO_INPUT_OUTPUT 3
#define BLE_GAP_EVENT_ENC_CHANGE 10
#define BLE_SM_ERR_CONFIRM_MISMATCH 4
#define BLE_HS_SM_US_ERR(x) (0x400 + (x))
struct ble_gap_event
{
    uint8_t type;
    struct
    {
        int status;
    } enc_change;
};
inline uint32_t esp_random() { return 4000000007u; }
struct NimBLEService
{
};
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
// The table of the stack: every start reserves room for one service more than the last, until the
// counters go back to zero. The entries have to go before their memory does.
struct MockGatt
{
    unsigned reserved = 0, registrations = 0, removals = 0, resets = 0;
    bool entries = false, failRegister = false, failRemove = false, busy = false;
};
inline MockGatt gatt;
struct NimBLEServer
{
    std::vector<uint16_t> mtus;
    std::vector<bool> paired; // With an authenticated link. Peers without an entry have none.
    NimBLEServerCallbacks *callbacks = nullptr;
    bool advertiseAgain = true;
    // A stopped service stays until a start without a connected peer.
    bool present = false, removed = false;
    void advertiseOnDisconnect(bool on) { advertiseAgain = on; }
    uint8_t getConnectedCount() const { return mtus.size(); }
    bool start()
    {
        gatt.entries = true;
        if (removed && mtus.empty())
        {
            ++gatt.removals;
            if (gatt.failRemove)
                return false;
            present = removed = false;
        }
        if (present)
        {
            ++gatt.registrations;
            ++gatt.reserved;
            if (gatt.failRegister)
                return false;
        }
        return true;
    }
    NimBLEService *getServiceByUUID(const char *)
    {
        static NimBLEService one;
        return present ? &one : nullptr;
    }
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
    static inline bool initOk = true, gapOk = true;
    static inline unsigned initCalls = 0, gapCalls = 0;
    static bool init(const char *)
    {
        ++initCalls;
        return initOk;
    }
    static inline bool secured = false, advertising = false;
    static inline uint32_t passkey = 0;
    static inline int power = 0, powerCalls = 0, bondsDeleted = 0;
    static inline bool bondsDeletable = true;
    static inline int (*gap)(ble_gap_event *, void *) = nullptr;
    static void setSecurityAuth(bool bonding, bool mitm, bool sc) { secured = bonding && mitm && sc; }
    static void setSecurityPasskey(uint32_t key) { passkey = key; }
    static void setSecurityIOCap(uint8_t) {}
    static bool setCustomGapHandler(int (*handler)(ble_gap_event *, void *))
    {
        ++gapCalls;
        if (!gapOk)
            return false;
        gap = handler;
        return true;
    }
    static bool setPower(int8_t dbm)
    {
        power = dbm;
        ++powerCalls;
        return true;
    }
    static bool stopAdvertising()
    {
        advertising = false;
        return true;
    }
    static bool deleteAllBonds()
    {
        ++bondsDeleted;
        return bondsDeletable;
    }
};
inline int ble_gatts_reset()
{
    ++gatt.resets;
    if (gatt.busy || NimBLEDevice::advertising || !NimBLEDevice::server->mtus.empty())
        return 15; // BLE_HS_EBUSY
    gatt.entries = false;
    return 0;
}
