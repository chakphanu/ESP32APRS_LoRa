#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "millis_timer.h"
#include "network/tx_power.h"
#include "network/wifi_scan.h"
#include <freertos/FreeRTOS.h>

#define log_d(...) ((void)0)
#define log_w(...) assert(!"warning")
enum wifi_mode_t { WIFI_MODE_NULL, WIFI_MODE_STA, WIFI_MODE_AP, WIFI_MODE_APSTA };
constexpr wifi_mode_t WIFI_OFF = WIFI_MODE_NULL;
enum wifi_power_t : int {};
constexpr int defaultPower = 80; // What the driver has after a start of the radio.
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

struct Station
{
    bool enable;
    char wifi_ssid[32], wifi_pass[64];
};

struct
{
    uint8_t wifi_mode = 0;
    Station wifi_sta[5] = {};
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
    bool ready = false; // Initialised: it holds what the flash has.
    wifi_mode_t planned = WIFI_MODE_NULL; // Set while the radio is off.
    int radioStarts = 0, apStarts = 0, addressSets = 0;
    bool apStarted = true; // Cleared to let the start of the access point time out.
    int power = defaultPower;
    bool staUp = false, apUp = false; // The STARTED bit of each interface.
    bool connected = false;
    std::string joined; // The network of that connection.
    std::string station; // Of the station settings of the driver.
    int drops = 0; // Disconnects of a station that was connected.
    // The name of the station interface, and the one of the last connection.
    std::string netifName, dhcpName;
} driver;
// Kept by the library while the radio is off.
static std::string hostName;
constexpr const char *defaultName = "esp32-default";

// What an earlier start of the device left in the flash. Older firmware stored there the
// open network that it had joined by itself.
constexpr const char *storedName = "ESP_DEFAULT", *storedPass = "", *storedStation = "cafe";

// The networks around, the strongest first.
struct Network
{
    const char *name;
    bool open;
};
static std::vector<Network> around = {{"home", false}};

static void onAir(const char *where);

bool wifiLowLevelInit(bool persistent)
{
    assert(!persistent); // Nothing goes to the flash.
    if (!driver.ready)
    {
        driver.ready = true;
        driver.name = storedName;
        driver.pass = storedPass;
        driver.station = storedStation;
    }
    return true;
}

constexpr int ESP_OK = 0, WIFI_IF_AP = 1, WIFI_AUTH_OPEN = 0, WIFI_AUTH_WPA2_PSK = 3, WIFI_CIPHER_TYPE_CCMP = 4;
struct wifi_config_t
{
    struct
    {
        uint8_t ssid[32], password[64], ssid_len, channel, max_connection;
        uint16_t beacon_interval;
        int authmode, pairwise_cipher;
    } ap;
    struct
    {
        uint8_t ssid[32];
    } sta;
};
constexpr int WIFI_IF_STA = 0;
int esp_wifi_set_mode(wifi_mode_t mode)
{
    assert(driver.ready && driver.mode == WIFI_MODE_NULL);
    driver.planned = mode;
    return ESP_OK;
}
int esp_wifi_set_config(int interface, const wifi_config_t *settings)
{
    const auto &ap = settings->ap;
    if (interface == WIFI_IF_STA)
    {
        assert(driver.planned & WIFI_MODE_STA);
        driver.station = reinterpret_cast<const char *>(settings->sta.ssid);
        return ESP_OK;
    }
    assert(interface == WIFI_IF_AP && (driver.planned & WIFI_MODE_AP));
    driver.name.assign(reinterpret_cast<const char *>(ap.ssid), ap.ssid_len);
    driver.pass = reinterpret_cast<const char *>(ap.password);
    assert((ap.authmode == WIFI_AUTH_WPA2_PSK) == !driver.pass.empty());
    assert(ap.channel == 1 && ap.max_connection == 4 && ap.beacon_interval == 100);
    return ESP_OK;
}

struct
{
    struct
    {
        bool begin();
        bool started() const { return driver.apUp; }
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
        // The event task sets the bit some time after mode(); a wait sees it.
        bool waitStatusBits(int, uint32_t)
        {
            driver.apUp = driver.apStarted && (driver.mode & WIFI_MODE_AP);
            return driver.apStarted;
        }
    } AP;
    struct
    {
        bool started() const { return driver.staUp; }
        bool waitStatusBits(int, uint32_t)
        {
            driver.staUp = driver.mode & WIFI_MODE_STA;
            return driver.staUp;
        }
    } STA;

    wifi_mode_t getMode() const { return driver.mode; }
    void mode(wifi_mode_t next)
    {
        if (!driver.mode && next)
        {
            driver.radioStarts++;
            driver.addressSets = 0;
            wifiLowLevelInit(false);
        }
        // A new station interface gets the name the library holds at this time.
        if ((next & WIFI_MODE_STA) && !(driver.mode & WIFI_MODE_STA))
            driver.netifName = hostName.empty() ? defaultName : hostName;
        if (!(next & WIFI_MODE_STA))
            driver.netifName.clear();
        if ((next & WIFI_MODE_AP) && !(driver.mode & WIFI_MODE_AP))
        {
            driver.apStarts++;
            // On the air from here on, before create().
            if (driver.name != config.wifi_ap_ssid || driver.pass != config.wifi_ap_pass)
            {
                fprintf(stderr, "mode %u: the radio starts with access point '%s', password '%s'\n",
                        config.wifi_mode, driver.name.c_str(), driver.pass.c_str());
                exit(1);
            }
        }
        if (!(next & WIFI_MODE_AP))
            for (IPAddress &part : driver.address)
                part = IPAddress();
        if (!next)
        {
            driver.ready = false;
            driver.power = defaultPower;
        }
        if (!(next & WIFI_MODE_STA))
            driver.staUp = driver.connected = false;
        if (!(next & WIFI_MODE_AP))
            driver.apUp = false;
        driver.mode = next;
    }
    // wifioff stops the station only; a running access point stays.
    void disconnect(bool wifiOff = false, bool = false, uint32_t = 0)
    {
        driver.drops += driver.connected;
        driver.connected = false;
        if (wifiOff)
            mode(wifi_mode_t(driver.mode & ~WIFI_MODE_STA));
    }
    void persistent(bool) {}
    void setHostname(const char *name) { hostName = name; } // Not the interface.
    // esp_wifi_set_max_tx_power() takes 8 to 84 quarters of a dBm.
    bool setTxPower(wifi_power_t power)
    {
        if ((!driver.staUp && !driver.apUp) || power < 8 || power > 84)
            return false;
        driver.power = power;
        return true;
    }
    bool isConnected() const { return driver.connected; }
    std::string SSID() const { return driver.connected ? driver.joined : ""; }
    // Joins what the driver holds, as AT+WIFI_CONNECT asks it to.
    void reconnect()
    {
        if (!(driver.mode & WIFI_MODE_STA) || driver.station.empty())
            return;
        driver.connected = true;
        driver.joined = driver.station;
    }
    wl_status_t status() const { return driver.connected ? WL_CONNECTED : WL_DISCONNECTED; }
    // The connection comes later, with an event.
    wl_status_t begin(const char *, const char *) { return WL_DISCONNECTED; }
    int softAPgetStationNum() const { return 0; }
    IPAddress softAPIP() const { return driver.address[0]; }
} WiFi;

bool decltype(WiFi.AP)::begin()
{
    WiFi.mode(wifi_mode_t(driver.mode | WIFI_MODE_AP));
    return waitStatusBits(ESP_NETIF_STARTED_BIT, 1000);
}

static uint32_t now = 0;
uint32_t millis() { return now; }
constexpr int portTICK_PERIOD_MS = 1;
void vTaskDelay(uint32_t ms) { now += ms; }
[[maybe_unused]] struct { unsigned getFreeHeap() const { return 0; } } ESP; // Only logged.

static wl_status_t stationResult = WL_CONNECTED;
static int runs = 0;
// As WiFiMulti of Arduino 3.3.13 picks and joins: an open network without its password.
struct
{
    struct Entry
    {
        std::string name, pass;
    };
    std::vector<Entry> list;
    bool allowOpen = false;

    void APlistClean()
    {
        onAir("wifiReloadAPList");
        list.clear();
    }
    bool addAP(const char *name, const char *pass = "")
    {
        list.push_back({name, pass});
        return true;
    }
    // Blocks for seconds, so the network of the access point is in use meanwhile.
    wl_status_t run()
    {
        runs++;
        assert(mockMutex && mockMutex->taken); // It reads the scan result by pointer.
        onAir("wifiMulti.run");
        driver.connected = false;
        for (const Network &network : around)
        {
            auto known = [&](const Entry &entry) { return entry.name == network.name; };
            if (allowOpen && network.open && std::none_of(list.begin(), list.end(), known))
                addAP(network.name);
            const auto entry = std::find_if(list.begin(), list.end(), known);
            if (entry == list.end() || (!network.open && entry->pass.empty()))
                continue;
            driver.station = network.name;
            driver.connected = stationResult == WL_CONNECTED;
            driver.joined = network.name;
            break;
        }
        driver.dhcpName = driver.netifName;
        return driver.connected ? WL_CONNECTED : WL_DISCONNECTED;
    }
    void setStrictMode(bool) {}
    void setAllowOpenAP(bool allow) { allowOpen = allow; }
} wifiMulti;

static int consoleLines = 0;
struct Console { void println(const char *) { consoleLines++; } } console;
namespace fw
{
namespace bus { Console *consoleStream() { return &console; } }
namespace feature { constexpr bool buoy = false; }
namespace settings
{
bool pausable = true;
int services = 0;
struct Pause { explicit operator bool() const { return pausable; } };
void service() { services++; }
}
namespace network
{
void stationConnected() {}
void restartStationRetry() {}
bool online(int) { return false; }
struct { void parked() {} } mqttLink;
}
}
int sampleLinks() { return 0; }
void serveRequests() {}
struct { void service() {} } pppRestart;
struct HealthCheck { static constexpr uint32_t reconnectedMs = 0; };
struct { void restart(uint32_t, uint32_t) {} } health, ntpTimer;
static MillisTimer stationTimer;

std::string currentAPSSID, currentAPPass;
int8_t currentAPIndex = -1;
static int webStarts = 0;
void webService() { webStarts++; }

unsigned long lastAPCheck = 0;
bool manualWiFi = false, wifiForceAP = false;
unsigned long wifiForceAPTimeout = 0;
std::atomic<bool> networkIdle{true};
static bool suspended = false;
int taskNetworkHandle = 1;
void vTaskSuspend(int) { suspended = true; }
void vTaskResume(int) { suspended = false; }
void msgBox(const char *) {}

static uint32_t passEndsAt = 0; // A pass of taskNetwork that runs beside the button.
void delay(uint32_t ms)
{
    now += ms;
    if (passEndsAt && now >= passEndsAt)
    {
        passEndsAt = 0;
        networkIdle = true;
    }
    onAir("delay");
}

#include "production.h"

// A saved power that the driver refuses is the nearest one that it takes.
static int onRadio() { return std::max(8, std::min<int>(config.wifi_power, 84)); }

// A radio that is on has the power of the settings, and an access point on the
// air is the one of the settings.
static void onAir(const char *where)
{
    // Saved settings are applied from the AP list on, so before it the radio may
    // still have the power of the old ones.
    if (driver.mode && driver.power != onRadio() && strcmp(where, "wifiReloadAPList"))
    {
        fprintf(stderr, "mode %u, at %s: transmit power %d, setting %d\n",
                config.wifi_mode, where, driver.power, config.wifi_power);
        exit(1);
    }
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

static void boot(uint8_t mode, const char *password, int8_t power = 8) // 2 dBm
{
    driver = Driver();
    hostName.clear();
    runs = 0;
    now = 0;
    suspended = false;
    manualWiFi = false;
    wifiForceAPTimeout = 0;
    wifiConfigChanged = false;
    stationTimer = MillisTimer();
    currentAPSSID.clear();
    currentAPPass.clear();
    currentAPIndex = -1;
    lastAPCheck = 0;
    config.wifi_sta[0] = {true, "home", "key"};
    config.wifi_mode = mode;
    config.wifi_power = power;
    snprintf(config.wifi_ap_ssid, sizeof(config.wifi_ap_ssid), "my-aprs");
    snprintf(config.wifi_ap_pass, sizeof(config.wifi_ap_pass), "%s", password);
    startWifi(wifiModeEffective());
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

// taskNetwork for some time, unless the button has parked it.
static void run(uint32_t ms)
{
    for (const uint32_t end = now + ms; now < end; now += 10)
    {
        if (suspended)
            continue;
        networkPass();
        onAir("pass of taskNetwork");
    }
}

// The radio is in the given mode, and manualWiFi says whether it is on.
static void expectRadio(const char *what, uint8_t mode)
{
    if (driver.mode == driverMode(mode) && manualWiFi == (mode != 0))
        return;
    fprintf(stderr, "mode %u, %s: driver mode %d instead of %d, manualWiFi %d\n",
            config.wifi_mode, what, driver.mode, driverMode(mode), manualWiFi);
    exit(1);
}

// DHCP gets the name of the settings, from the first connection on.
static void hostNames()
{
    stationResult = WL_CONNECTED;
    for (uint8_t mode : {WIFI_STA_FIX, WIFI_AP_STA_FIX})
    {
        for (const char *name : {"my-station", ""}) // Empty: the library's own.
        {
            const std::string wanted = name[0] ? name : defaultName;
            snprintf(config.host_name, sizeof(config.host_name), "%s", name);
            boot(mode, "secret-password");
            assert(driver.dhcpName == wanted);
            wifiConnection();
            assert(driver.dhcpName == wanted);

            // A running interface keeps its name until it is rebuilt.
            snprintf(config.host_name, sizeof(config.host_name), "renamed");
            wifiApplyConfig();
            assert(driver.netifName == wanted);
            wifiConnection();
            assert(driver.dhcpName == "renamed");
        }
    }
    snprintf(config.host_name, sizeof(config.host_name), "aprs");
}

// The station joins the networks of the settings only, not an open one that is around or in
// the flash of the driver.
static void configuredNetworksOnly()
{
    stationResult = WL_CONNECTED;
    for (uint8_t mode : {WIFI_STA_FIX, WIFI_AP_STA_FIX})
    {
        around = {{"cafe", true}};
        boot(mode, "secret-password");
        assert(!driver.connected);
        // Every radio that starts forgets the station of the flash.
        for (int rebuild = 0; rebuild < 2; rebuild++)
        {
            WiFi.reconnect(); // AT+WIFI_CONNECT
            if (driver.connected)
            {
                fprintf(stderr, "mode %u: joined the open network '%s' of the flash or of the air\n",
                        mode, driver.joined.c_str());
                exit(1);
            }
            wifiConnection();
            run(60000);
            assert(!driver.connected);
        }

        around = {{"cafe", true}, {"home", false}};
        run(60000);
        assert(driver.connected && driver.joined == "home");
        assert(wifiMulti.list.size() == 1);

        // A station without a password is a choice of the user.
        config.wifi_sta[0] = {true, "cafe", ""};
        wifiApplyConfig();
        run(60000);
        assert(driver.connected && driver.joined == "cafe");
        config.wifi_sta[0] = {true, "home", "key"};
    }
    around = {{"home", false}};
}

// The button switches the radio off, and on again after a while.
static void buttonCycles()
{
    for (uint8_t mode : {WIFI_AP_FIX, WIFI_STA_FIX, WIFI_AP_STA_FIX})
    {
        for (uint32_t offMs : {0u, 5000u, 60000u})
        {
            for (wl_status_t result : {WL_CONNECTED, WL_DISCONNECTED})
            {
                stationResult = result;
                boot(mode, "secret-password");
                run(10000);
                expectRadio("before the button", mode);
                pressWifiButton();
                assert(suspended && !manualWiFi && driver.mode == WIFI_MODE_NULL);
                run(offMs);
                const int apStarts = driver.apStarts;
                driver.drops = 0;
                pressWifiButton();
                run(20000);
                expectRadio("after the button", mode);
                if (mode & WIFI_AP_FIX) // Once on the air, its address set once.
                    assert(driver.apStarts == apStarts + 1 && driver.addressSets == 1);
                if ((mode & WIFI_STA_FIX) && result == WL_CONNECTED)
                    assert(driver.connected && driver.drops == 0);
            }
        }
    }

    // The button waits for the end of a pass, but not for a long one.
    for (uint32_t passMs : {2u, 900u, 5000u})
    {
        stationResult = WL_CONNECTED;
        boot(WIFI_AP_FIX, "secret-password");
        run(1000);
        networkIdle = false;
        passEndsAt = now + passMs;
        const uint32_t start = now;
        fw::settings::services = 0;
        pressWifiButton();
        const bool taken = passMs < 1000;
        assert(suspended == taken && manualWiFi != taken);
        assert((driver.mode == WIFI_MODE_NULL) == taken);
        assert(networkIdle == taken && fw::settings::services > 0 && now - start <= 1000);
        passEndsAt = 0;
        networkIdle = true;
    }

    // Settings that cannot pause leave the task as it was.
    boot(WIFI_AP_FIX, "secret-password");
    fw::settings::pausable = false;
    pressWifiButton();
    fw::settings::pausable = true;
    assert(!suspended && manualWiFi && networkIdle);

    // A radio that the settings switch off stays off.
    boot(0, "secret-password");
    for (int press = 0; press < 3; press++)
    {
        pressWifiButton();
        run(5000);
        assert(!suspended);
        expectRadio("button with WiFi off", 0);
    }

    // The forced access point keeps its one deadline.
    for (uint8_t saved : {uint8_t(0), uint8_t(WIFI_STA_FIX), uint8_t(WIFI_AP_STA_FIX)})
    {
        for (uint32_t offMs : {5000u, 90000u})
        {
            stationResult = WL_CONNECTED;
            wifiForceAP = true;
            boot(saved, "secret-password");
            const unsigned long deadline = wifiForceAPTimeout;
            assert(deadline != 0);
            run(10000);
            pressWifiButton();
            run(offMs);
            driver.drops = 0;
            pressWifiButton();
            run(5000);
            if (offMs < 60000)
            {
                assert(wifiForceAP && wifiForceAPTimeout == deadline);
                expectRadio("forced AP after the button", saved | WIFI_AP_FIX);
                run(60000);
            }
            assert(!wifiForceAP && wifiForceAPTimeout == 0);
            expectRadio("after the deadline", saved);
            if (saved & WIFI_STA_FIX)
                assert(driver.connected && driver.drops == 0);
        }
    }
}

// While a command has the scan result, no attempt scans and the next one comes as ever.
static void scanInUse()
{
    stationResult = WL_CONNECTED;
    boot(WIFI_STA_FIX, "secret-password");
    {
        const fw::network::ScanLease command;
        assert(command && !fw::network::ScanLease());
        for (int rebuild = 0; rebuild < 2; rebuild++)
        {
            runs = 0;
            mockWait = 0;
            wifiConnection();
            assert(runs == 0 && !driver.connected && mockWait == 10000);
        }
        currentAPIndex = -1; // With one known, the retry joins it without a scan.
        mockWait = 0;
        run(60000); // The retry of the task takes the list.
        assert(runs == 0 && !driver.connected && mockWait == 10000 && mockMutex->taken);
    }
    run(60000);
    assert(runs == 1 && driver.connected && !mockMutex->taken);
}

int main()
{
    scanInUse();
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

    // Saved settings applied to a running radio and to one that is off.
    for (uint8_t mode : {WIFI_AP_STA_FIX, WIFI_STA_FIX, WIFI_AP_FIX})
    {
        for (uint8_t before : {uint8_t(0), mode})
        {
            boot(before, "secret-password");
            config.wifi_mode = mode;
            config.wifi_power = 34; // The user changes the power too.
            wifiApplyConfig();
            onAir("end of wifiApplyConfig");
            assert(driver.mode == driverMode(mode));
        }
    }

    // The older web page saved -1 dBm, and an AT command saves any int8.
    for (int8_t power : {int8_t(-128), int8_t(-4), int8_t(84), int8_t(127)})
        boot(WIFI_AP_STA_FIX, "secret-password", power);

    buttonCycles();
    hostNames();
    configuredNetworksOnly();

    driver = Driver();
    driver.apStarted = false;
    config.wifi_mode = WIFI_AP_FIX;
    startWifi(WIFI_AP_FIX);
    assert(consoleLines == 1);
    puts("access_point: ok");
}
