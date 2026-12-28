#include "events.h"
#include "main.h"
#include "ppp_control.h"

#include <esp_wifi.h>
#ifdef PPPOS
#include <PPP.h>
#include <lwip/dns.h>
#include <lwip/tcpip.h>
#endif

#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <thread>

using fw::network::listenToEvents;
using fw::network::StationRetry;
using fw::network::takeRequests;
using Request = StationRetry::Request;

volatile bool systemRebootPending;
static std::atomic<uint32_t> now{100000};
uint32_t millis() { return now; }
#ifdef PPPOS
static int pppDeferred;
static uint32_t pppDelay;
// The session as the driver has it and as the owner of the modem publishes it.
static void modemIs(bool online)
{
    PPP.online = online;
    publishPppUp(online);
}
void deferPppRestart(uint32_t delayMs)
{
    ++pppDeferred;
    pppDelay = delayMs;
}
#endif

static void post(arduino_event_id_t event, const arduino_event_info_t &info = {})
{
    for (auto callback : Network.callbacks)
        callback(event, info);
}

// The station stays on an open network only if the settings name it without a password.
static void openNetworks()
{
    const std::string longest(31, 'n');
    config.wifi_sta[0] = {true, "home", "key"};
    config.wifi_sta[1] = {true, "library", ""};
    config.wifi_sta[2] = {false, "cafe", ""};
    config.wifi_sta[3] = {true, "", ""};
    snprintf(config.wifi_sta[4].wifi_ssid, sizeof(config.wifi_sta[4].wifi_ssid), "%s", longest.c_str());
    config.wifi_sta[4].enable = true;
    fw::network::restartStationRetry();
    takeRequests();

    auto connect = [](const std::string &name, int authmode) {
        arduino_event_info_t info{};
        memcpy(info.wifi_sta_connected.ssid, name.data(), name.size());
        info.wifi_sta_connected.ssid_len = name.size();
        info.wifi_sta_connected.authmode = authmode;
        stationsLeft = 0;
        post(ARDUINO_EVENT_WIFI_STA_CONNECTED, info);
        const bool kept = !stationsLeft;
        assert(takeRequests().renewVpn == kept); // A network that is left is no uplink.
        return kept;
    };
    // An open one of the name of a protected, a disabled or no station at all.
    for (const char *name : {"home", "cafe", "neighbour", "librar", "library2", ""})
        assert(!connect(name, WIFI_AUTH_OPEN));
    assert(connect("library", WIFI_AUTH_OPEN) && connect(longest, WIFI_AUTH_OPEN));
    assert(connect("home", WIFI_AUTH_WPA2_PSK) && connect("neighbour", WIFI_AUTH_WPA2_PSK));
    for (auto &station : config.wifi_sta)
        station = {};
}

// The rules as they were written inside the event handler and taskNetwork.
struct Legacy
{
    uint32_t attempt = 0;
    unsigned drops = 0;
    bool disconnecting = false, full = false, again = false;

    bool dropped(uint32_t time)
    {
        ++drops;
        if (time <= attempt + 5000)
            return false;
        attempt = time;
        if (!disconnecting && drops > 10)
        {
            drops = 0;
            disconnecting = full = true;
        }
        else
        {
            again = true;
        }
        return true;
    }
    Request take()
    {
        const Request request = full ? Request::Rebuild : again ? Request::Reconnect : Request::None;
        full = again = false;
        return request;
    }
};

static void rules()
{
    std::mt19937 random(1);
    unsigned seen[3] = {};
    for (int run = 0; run < 200; ++run)
    {
        StationRetry retry;
        Legacy legacy;
        uint32_t time = 0;
        for (int i = 0; i < 1000; ++i)
        {
            time += random() % (run % 2 ? 9000 : 900);
            switch (random() % 40)
            {
            case 0:
                retry.connected();
                legacy.drops = 0;
                legacy.disconnecting = legacy.full = legacy.again = false;
                break;
            case 1:
                retry.restart();
                legacy.drops = legacy.attempt = 0;
                legacy.disconnecting = legacy.full = legacy.again = false;
                break;
            case 2: case 3: case 4: case 5: case 6: case 7:
            {
                const Request request = retry.take();
                assert(request == legacy.take());
                ++seen[int(request)];
                break;
            }
            default:
                assert(retry.dropped(time) == legacy.dropped(time));
            }
        }
    }
    assert(seen[0] && seen[1] && seen[2]);

    for (bool settingsChanged : {false, true})
    {
        StationRetry retry;
        for (unsigned i = 1; i <= 11; ++i)
            assert(retry.dropped(i * 6000));
        if (settingsChanged)
            retry.restart();
        else
            retry.connected();
        assert(retry.take() == Request::None);
        assert(retry.dropped(72000) && retry.take() == Request::Reconnect);
    }

    // The five seconds also end across the wrap of the clock.
    StationRetry retry;
    assert(retry.dropped(UINT32_MAX - 1000) && !retry.dropped(3999) && retry.dropped(4000));
}

// Mode B creates the task again and again.
static void restarts()
{
    for (int i = 0; i < 3; ++i)
    {
        listenToEvents();
        assert(Network.callbacks.size() == 1 && takeRequests().station == Request::None);
        now += 6000;
        post(ARDUINO_EVENT_WIFI_STA_CONNECTED);
        post(ARDUINO_EVENT_WIFI_STA_DISCONNECTED); // Left behind for the next task.
    }
    listenToEvents();
    const auto requests = takeRequests();
    assert(requests.station == Request::None && !requests.renewVpn);
    fw::network::restartStationRetry();
}

static void handler()
{
    assert(takeRequests().station == Request::None);
    for (int i = 0; i < 5; ++i) // Forgotten as soon as the station is up again.
    {
        now += 6000;
        post(ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    }
    post(ARDUINO_EVENT_WIFI_STA_CONNECTED);
    auto requests = takeRequests();
    assert(requests.station == Request::None && requests.renewVpn && requests.renewVpnAt == now + 3000);
    assert(!takeRequests().renewVpn);

    for (int i = 0; i < 10; ++i)
    {
        bool moves = false; // Only a modem that is up can take the tunnel over.
#ifdef PPPOS
        moves = i % 2;
        modemIs(moves);
#endif
        now += 6000;
        post(ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
        requests = takeRequests();
        assert(requests.station == Request::Reconnect);
        assert(requests.renewVpn == moves && (!moves || requests.renewVpnAt == now + 1000));
    }
    now += 6000;
    post(ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    assert(takeRequests().station == Request::Rebuild);

    systemRebootPending = true;
    now += 6000;
    post(ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    assert(takeRequests().station == Request::None);
    systemRebootPending = false;
#ifdef PPPOS
    post(ARDUINO_EVENT_PPP_CONNECTED);
    assert(takeRequests().renewVpn);
    WiFi.up = true;
    post(ARDUINO_EVENT_PPP_CONNECTED);
    assert(!takeRequests().renewVpn);
    WiFi.up = false;
    arduino_event_info_t lease{};
    lease.got_ip.ip_info = {{7}, {8}, {9}};
    for (auto down : {ARDUINO_EVENT_PPP_LOST_IP, ARDUINO_EVENT_PPP_DISCONNECTED, ARDUINO_EVENT_PPP_STOP})
    {
        post(ARDUINO_EVENT_PPP_GOT_IP, lease);
        auto details = fw::network::modemInfo();
        assert(details.ip == 7 && details.gateway == 8 && details.netmask == 9);
        post(down);
        // A modem query started before the loss must not restore this lease.
        details.rssi = -73;
        publishPppDetails(details);
        const auto after = fw::network::modemInfo();
        assert(!after.ip && !after.gateway && !after.netmask && after.rssi == -73);
    }
    assert(pppDeferred == 2 && pppDelay == 60000);
    // The access point shares the modem link while it has an address.
    assert((WiFi.AP.napt == std::vector<bool>{true, false, true, false, true, false}));
#endif
}

#ifdef PPPOS
// Modem replies and address events have different owners.
static void modemSnapshots()
{
    resetPppStatus();
    auto details = idleModem;
    strcpy(details.model, "sample");
    details.rssi = -70;
    std::thread events([] {
        for (uint32_t i = 1; i <= 5000; ++i)
            publishPppAddress(i, i + 1, i + 2);
    });
    std::thread replies([&] {
        for (unsigned i = 0; i < 5000; ++i)
            publishPppDetails(i % 2 ? details : idleModem);
    });
    for (unsigned i = 0; i < 5000; ++i)
    {
        const auto sample = fw::network::modemInfo();
        assert(sample.ip ? sample.gateway == sample.ip + 1 && sample.netmask == sample.ip + 2
                         : !sample.gateway && !sample.netmask);
        assert((sample.rssi == -70 && !strcmp(sample.model, "sample")) ||
               (sample.rssi == -127 && !strcmp(sample.model, "N/A")));
        const int rssi = fw::network::modemRssi();
        assert(rssi == -70 || rssi == -127);
    }
    events.join();
    replies.join();
    const auto last = fw::network::modemInfo();
    assert(last.ip == 5000 && last.rssi == -70);
    resetPppStatus();
    assert(!fw::network::modemInfo().ip && fw::network::modemRssi() == -127);
}

bool coreLocked = false;
static ip_addr_t asked[3];
const ip_addr_t *dns_getserver(uint8_t i) { assert(coreLocked && i < 3); return &asked[i]; }
void dns_setserver(uint8_t i, const ip_addr_t *server) { assert(coreLocked && i < 3); asked[i] = *server; }

// A link brings its servers, as DHCP and PPP write them: a second one only if there is one.
static void brings(uint32_t first, uint32_t second)
{
    asked[0] = {first, true};
    if (second)
        asked[1] = {second, true};
}
static bool uses(uint32_t first, uint32_t second)
{
    assert(!coreLocked);
    return asked[0].addr == first && asked[1].addr == second && asked[2].addr == 99;
}

// Names are looked up at the servers of the link that carries the traffic.
static void nameServers()
{
    asked[2] = {99, true}; // The server of last resort is not ours.
    auto stationUp = [](uint32_t first, uint32_t second) {
        brings(first, second);
        WiFi.up = true;
        post(ARDUINO_EVENT_WIFI_STA_GOT_IP);
    };
    auto stationDown = [] {
        WiFi.up = false;
        post(ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    };
    auto modem = [](uint32_t first, uint32_t second) {
        brings(first, second);
        modemIs(true);
        post(ARDUINO_EVENT_PPP_GOT_IP);
    };
    modemIs(false);
    stationUp(1, 0);
    assert(uses(1, 0));
    modem(11, 12); // Comes up last, but the station carries the traffic.
    assert(uses(1, 0));
    stationDown();
    assert(uses(11, 12));
    // A new station shares the modem's first server. Only its second is stale.
    stationUp(11, 0);
    assert(uses(11, 0));
    stationDown();
    assert(uses(11, 12));
    modem(13, 14); // Another network, while it is the only link.
    assert(uses(13, 14));
    stationUp(2, 0); // The second server of the list is still that of the modem.
    assert(uses(2, 0));
    modem(13, 14);
    assert(uses(2, 0));
    stationUp(3, 4);
    assert(uses(3, 4));
    // The same rule applies to a new modem lease.
    modem(3, 0);
    assert(uses(3, 4));
    stationDown();
    assert(uses(3, 0));
    stationUp(3, 4);
    assert(uses(3, 4));
    asked[0].v4 = asked[1].v4 = false; // Only IPv6: what is known stays.
    post(ARDUINO_EVENT_WIFI_STA_GOT_IP);
    assert(uses(3, 4));
    modemIs(false);
    stationDown(); // No link at all: nothing to change.
    assert(uses(3, 4));
}
#else
static void nameServers() {}
#endif

#ifdef PPPOS
// What modemUp() answers follows the events at once, and stays false while the owner takes the modem down.
static void publishedLink()
{
    using fw::network::modemUp;
    modemIs(false);
    post(ARDUINO_EVENT_PPP_CONNECTED);
    assert(modemUp());
    for (auto down : {ARDUINO_EVENT_PPP_LOST_IP, ARDUINO_EVENT_PPP_DISCONNECTED, ARDUINO_EVENT_PPP_STOP})
    {
        post(ARDUINO_EVENT_PPP_CONNECTED);
        post(down);
        assert(!modemUp());
    }
    modemIs(true);
    closePppLink();
    assert(!modemUp());
    post(ARDUINO_EVENT_PPP_CONNECTED); // Late, or of the session that is ended.
    publishPppUp(true);
    assert(!modemUp());
    openPppLink();
    assert(!modemUp()); // Nothing from before counts.
    post(ARDUINO_EVENT_PPP_CONNECTED);
    assert(modemUp());
    modemIs(false);
    takeRequests();
}
#endif

// Exercise the handoff with concurrent events and cancellation on recovery.
static void contention()
{
    fw::network::restartStationRetry();
    takeRequests();
    std::atomic<bool> running{true}, firstTaken{false};
    unsigned taken = 0;
    std::thread events([&] {
        for (int i = 0; i < 5000; ++i)
        {
            now += 6000;
            post(i % 50 == 49 ? ARDUINO_EVENT_WIFI_STA_CONNECTED : ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
            // Let the owner observe at least one request before the flood.
            // Later requests may legitimately be cancelled before it runs.
            if (i == 0)
                while (!firstTaken)
                    std::this_thread::yield();
        }
        running = false;
    });
    while (running)
    {
        const auto requests = takeRequests();
        if (requests.station != Request::None)
        {
            ++taken;
            firstTaken = true;
        }
        if (requests.station == Request::Rebuild)
            fw::network::stationConnected();
    }
    events.join();
    taken += takeRequests().station != Request::None;
    assert(taken && taken <= 4900 && takeRequests().station == Request::None);
}

int main()
{
    rules();
    restarts();
    handler();
    openNetworks();
    nameServers();
#ifdef PPPOS
    modemSnapshots();
    publishedLink();
#endif
    contention();
    puts("Network events passed");
}
