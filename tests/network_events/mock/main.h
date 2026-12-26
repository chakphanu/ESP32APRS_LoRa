#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

inline void log_d(const char *, ...) {}
inline void log_i(const char *, ...) {}
uint32_t millis();
extern volatile bool systemRebootPending;

struct Station
{
    bool enable;
    char wifi_ssid[32], wifi_pass[64];
};

inline struct Configuration
{
    bool vpn = true, ppp_napt = true, ppp_enable = true;
    Station wifi_sta[5] = {};
} config;

struct IPAddress
{
    explicit IPAddress(uint32_t) {}
    std::string toString() const { return ""; }
};

enum arduino_event_id_t
{
    ARDUINO_EVENT_PPP_START,
    ARDUINO_EVENT_PPP_CONNECTED,
    ARDUINO_EVENT_PPP_GOT_IP,
    ARDUINO_EVENT_PPP_LOST_IP,
    ARDUINO_EVENT_PPP_DISCONNECTED,
    ARDUINO_EVENT_PPP_STOP,
    ARDUINO_EVENT_WIFI_AP_START,
    ARDUINO_EVENT_WIFI_AP_STACONNECTED,
    ARDUINO_EVENT_WIFI_AP_STADISCONNECTED,
    ARDUINO_EVENT_WIFI_AP_STAIPASSIGNED,
    ARDUINO_EVENT_WIFI_AP_PROBEREQRECVED,
    ARDUINO_EVENT_WIFI_AP_STOP,
    ARDUINO_EVENT_WIFI_STA_CONNECTED,
    ARDUINO_EVENT_WIFI_STA_DISCONNECTED,
    ARDUINO_EVENT_WIFI_STA_GOT_IP,
};
struct Address
{
    uint32_t addr;
};
struct arduino_event_info_t
{
    struct
    {
        struct
        {
            Address ip, gw, netmask;
        } ip_info;
    } got_ip;
    struct
    {
        Address ip;
    } wifi_ap_staipassigned;
    struct
    {
        int reason;
    } wifi_sta_disconnected;
    struct
    {
        uint8_t ssid[32], ssid_len;
        int authmode = 3; // WPA2-PSK
    } wifi_sta_connected;
};

inline struct Access
{
    struct
    {
        std::vector<bool> napt;
        void enableNAPT(bool on) { napt.push_back(on); }
    } AP;
    std::atomic<bool> up{false};
    bool isConnected() { return up; }
    int getMode() { return 1; }
} WiFi;

inline struct Events
{
    using Callback = void (*)(arduino_event_id_t, arduino_event_info_t);
    std::vector<Callback> callbacks;
    void onEvent(Callback callback) { callbacks.push_back(callback); }
} Network;
