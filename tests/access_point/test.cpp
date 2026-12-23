#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

#define log_d(...) ((void)0)
enum wifi_mode_t { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA };
constexpr wifi_mode_t WIFI_OFF = WIFI_MODE_NULL;
enum wifi_power_t { anyPower };
enum wl_status_t { WL_CONNECTED, WL_DISCONNECTED };
constexpr int ESP_NETIF_STARTED_BIT = 1;

struct IPAddress
{
    uint32_t value = 0;
    IPAddress() = default;
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
        : value(uint32_t(a) << 24 | uint32_t(b) << 16 | uint32_t(c) << 8 | d) {}
    bool operator==(const IPAddress &other) const { return value == other.value; }
    std::string toString() const { return ""; }
};

struct
{
    uint8_t wifi_mode = 0;
    int8_t wifi_power = 0;
    char wifi_ap_ssid[32] = "", wifi_ap_pass[64] = "";
    char host_name[32] = "aprs";
} config;

// What the driver holds. It loses all of it when the radio is switched off.
struct Driver
{
    wifi_mode_t mode = WIFI_MODE_NULL;
    std::string name, pass;
    IPAddress address[5]; // ip, gateway, mask, first lease, dns
    int radioStarts = 0, apStarts = 0, addressSets = 0;
    bool apStarted = true; // Cleared to let the start of the access point time out.
} driver;

static void onAir(const char *where);

struct
{
    struct
    {
        bool begin();
        bool config(IPAddress ip, IPAddress gateway, IPAddress mask, IPAddress lease, IPAddress dns)
        {
            assert(driver.mode & WIFI_MODE_AP); // The interface must exist.
            const IPAddress next[5] = {ip, gateway, mask, lease, dns};
            for (int i = 0; i < 5; i++)
                driver.address[i] = next[i];
            driver.addressSets++;
            return true;
        }
        bool create(const char *name, const char *pass)
        {
            begin();
            driver.name = name;
            driver.pass = pass;
            return true;
        }
        bool waitStatusBits(int, uint32_t) { return driver.apStarted; }
    } AP;

    wifi_mode_t getMode() const { return driver.mode; }
    void mode(wifi_mode_t next)
    {
        if (!driver.mode && next)
        {
            driver.radioStarts++;
            driver.addressSets = 0;
        }
        if ((next & WIFI_MODE_AP) && !(driver.mode & WIFI_MODE_AP))
        {
            driver.apStarts++;
            if (driver.name.empty())
                driver.name = "ESP_DEFAULT";
        }
        if (!(next & WIFI_MODE_AP))
            for (IPAddress &part : driver.address)
                part = IPAddress();
        if (!next)
        {
            driver.name.clear();
            driver.pass.clear();
        }
        driver.mode = next;
    }
    // wifioff stops the station only; a running access point stays.
    void disconnect(bool wifiOff, bool, uint32_t)
    {
        if (wifiOff)
            mode(wifi_mode_t(driver.mode & ~WIFI_MODE_STA));
    }
    void persistent(bool) {}
    void setHostname(const char *) { onAir("setHostname"); }
    void setTxPower(wifi_power_t) {}
    IPAddress softAPIP() const { return driver.address[0]; }
} WiFi;

bool decltype(WiFi.AP)::begin()
{
    WiFi.mode(wifi_mode_t(driver.mode | WIFI_MODE_AP));
    return true;
}

static wl_status_t stationResult = WL_CONNECTED;
static int runs = 0;
struct
{
    // Blocks for seconds, so the network of the access point is in use meanwhile.
    wl_status_t run()
    {
        runs++;
        onAir("wifiMulti.run");
        return stationResult;
    }
    void setStrictMode(bool) {}
    void setAllowOpenAP(bool) {}
} wifiMulti;

static int consoleLines = 0;
struct Console { void println(const char *) { consoleLines++; } } console;
namespace fw
{
namespace bus { Console *consoleStream() { return &console; } }
namespace network { void stationConnected() {} }
}
struct HealthCheck { static constexpr uint32_t reconnectedMs = 0; };
struct { void restart(uint32_t, uint32_t) {} } health, ntpTimer;

bool manualWiFi = false, wifiForceAP = false;
unsigned long wifiForceAPTimeout = 0;

uint8_t wifiModeEffective() { return config.wifi_mode; }
uint32_t millis() { return 0; }
void delay(uint32_t) { onAir("delay"); }
void wifiReloadAPList() { onAir("wifiReloadAPList"); }
void wifiTrackCurrentAP() {}

#include "production.h"

// An access point on the air is the one of the settings.
static void onAir(const char *where)
{
    if (!(driver.mode & WIFI_MODE_AP))
        return;
    const IPAddress wanted[5] = {ap_ip, ap_ip, ap_mask, ap_leaseStart, ap_dns};
    bool address = true;
    for (int i = 0; i < 5; i++)
        address = address && driver.address[i] == wanted[i];
    if (driver.name == config.wifi_ap_ssid && driver.pass == config.wifi_ap_pass && address)
        return;
    fprintf(stderr, "mode %u, at %s: access point '%s', password '%s', address %s\n",
            config.wifi_mode, where, driver.name.c_str(), driver.pass.c_str(),
            address ? "configured" : "not configured");
    exit(1);
}

static void boot(uint8_t mode, const char *password)
{
    driver = Driver();
    runs = 0;
    config.wifi_mode = mode;
    snprintf(config.wifi_ap_ssid, sizeof(config.wifi_ap_ssid), "my-aprs");
    snprintf(config.wifi_ap_pass, sizeof(config.wifi_ap_pass), "%s", password);
    startWifi(mode);
    onAir("end of startWifi");
}

// The radio is on in the mode of the settings, and each start set the address once.
static void expect(uint8_t mode)
{
    assert(driver.mode == driverMode(mode));
    if (mode & WIFI_AP_FIX)
        assert(driver.addressSets == 1);
    else
        assert(driver.apStarts == 0 && driver.addressSets == 0);
}

int main()
{
    for (const char *password : {"secret-password", ""}) // Empty: open by choice.
    {
        for (uint8_t mode : {WIFI_AP_STA_FIX, WIFI_STA_FIX, WIFI_AP_FIX})
        {
            for (wl_status_t result : {WL_CONNECTED, WL_DISCONNECTED})
            {
                stationResult = result;
                boot(mode, password);
                expect(mode);
                assert(runs == ((mode & WIFI_STA_FIX) ? 1 : 0));
                if (!(mode & WIFI_STA_FIX))
                    continue; // Nothing rebuilds a radio without a station.
                for (int rebuild = 0; rebuild < 2; rebuild++)
                {
                    const int starts = driver.radioStarts;
                    wifiConnection();
                    onAir("end of wifiConnection");
                    assert(driver.radioStarts == starts + 1);
                    expect(mode);
                }
                assert(runs == 3);
            }
        }
    }

    boot(0, "secret-password");
    expect(0);
    assert(consoleLines == 0);

    driver = Driver();
    driver.apStarted = false;
    config.wifi_mode = WIFI_AP_FIX;
    startWifi(WIFI_AP_FIX);
    assert(consoleLines == 1);
    puts("access_point: ok");
}
