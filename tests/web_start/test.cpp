#include <cassert>
#include <cstdint>
#include <cstdio>
#include <string>
#include "app/memory_ledger.h"

#define log_d(...) ((void)0)
constexpr uint8_t WIFI_AP_FIX = 1, WIFI_STA_FIX = 2, WIFI_AP_STA_FIX = 3;
enum wifi_mode_t { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA };

struct Station { bool enable = false; const char *wifi_ssid = "", *wifi_pass = ""; };
struct { uint8_t wifi_mode = 0; int8_t wifi_power = 0; Station wifi_sta[5]; } config;
struct
{
    wifi_mode_t current = WIFI_MODE_NULL;
    wifi_mode_t getMode() const { return current; }
    void mode(wifi_mode_t next) { current = next; }
    bool isConnected() const { return false; }
    void disconnect(bool, bool) {}
} WiFi;
void radioMode(wifi_mode_t mode) { WiFi.mode(mode); } // See tests/access_point.
struct { void restart(uint32_t, uint32_t) {} } stationTimer;
namespace fw { namespace network { void restartStationRetry() {} } }

std::string currentAPSSID, currentAPPass;
int currentAPIndex = -1;
int webStarts = 0;
bool manualWiFi = false;

uint8_t wifiModeEffective() { return config.wifi_mode; }
uint32_t millis() { return 0; }
void wifiReloadAPList() {}
// The server needs the network stack, which a mode brings up.
void startAccessPoint(bool) { assert(WiFi.getMode() & WIFI_MODE_AP); }
void webService();

#include "production.h"

static void apply(uint8_t mode)
{
    config.wifi_mode = mode;
    wifiApplyConfig();
}

int main()
{
    apply(0);
    assert(webStarts == 0); // Nothing to serve on.
    for (uint8_t mode : {WIFI_STA_FIX, WIFI_AP_FIX, WIFI_AP_STA_FIX, uint8_t(0), WIFI_AP_FIX})
    {
        apply(mode);
        assert(webStarts == 1);
    }
    puts("web_start: ok");
}
