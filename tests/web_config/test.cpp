#include "config_persistence.h"
#include "config.h"
#include "network/ntp.h"
#include "main.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"

#include <cstdlib>
#include <atomic>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#include <type_traits>

Configuration config;
static bool enforceEdit = false;
static bool radioLocked = false;
static bool radioAvailable = true;
static bool ax25_stateTx = false;
static bool rf2TxBusy = false;
static unsigned writes = 0;
static unsigned radioInits = 0;
static unsigned gnssStarts = 0;
static unsigned loads = 0;
static std::function<bool(const Configuration &)> writeBackend;
static std::function<bool(Configuration &)> loadBackend;
static std::function<bool()> radioBackend;

struct String : std::string
{
    using std::string::string;
    using std::string::operator=;
    String(std::string value) : std::string(std::move(value)) {}
    explicit String(int value) : std::string(std::to_string(value)) {}
    long toInt() const { return strtol(c_str(), nullptr, 10); }
    float toFloat() const { return strtof(c_str(), nullptr); }
    char charAt(size_t index) const { return at(index); }
};

using boolean = bool;
static bool isDigit(char c) { return c >= '0' && c <= '9'; }
#pragma GCC diagnostic push
// The production validator uses int with the Arduino String length.
#pragma GCC diagnostic ignored "-Wsign-compare"
#include "isValidNumber.inc"
#pragma GCC diagnostic pop

#define constrain(value, low, high) ((value) < (low) ? (low) : ((value) > (high) ? (high) : (value)))
struct AsyncWebServerRequest
{
    std::vector<std::pair<String, String>> arguments;
    int status = 0;
    std::string body;
    unsigned writesWhenSent = 0;
    bool loggedIn = true;

    bool authenticate(const char *user, const char *password) const
    {
        assert(user == config.http_username && password == config.http_password);
        return loggedIn;
    }
    void requestAuthentication() { send(401, "text/html", ""); }

    AsyncWebServerRequest(std::initializer_list<std::pair<String, String>> args) : arguments(args) {}
    bool hasArg(const char *name) const
    {
        for (const auto &arg : arguments)
            if (arg.first == name)
                return true;
        return false;
    }

    size_t args() const { return arguments.size(); }
    const String &argName(size_t i) const
    {
        if (enforceEdit)
            assert(mock::ownsDataLock);
        return arguments.at(i).first;
    }
    const String &arg(size_t i) const
    {
        if (enforceEdit)
            assert(mock::ownsDataLock);
        return arguments.at(i).second;
    }

    template<class Index> const String &argName(Index) const = delete;
    template<class Index> const String &arg(Index) const = delete;

    void send(int code, const char *type, const String &message)
    {
        assert(!mock::ownsDataLock && !radioLocked);
        assert(!strcmp(type, "text/html"));
        assert(status == 0);
        status = code;
        body = message;
        writesWhenSent = writes;
    }
};

static void checkIndexTypes(AsyncWebServerRequest *request)
{
#include "indexTypes.inc"
}

bool saveConfiguration(const char *filename, const Configuration &snapshot)
{
    assert(strcmp(filename, "/default.cfg") == 0);
    assert(!mock::ownsDataLock && !radioLocked);
    if (enforceEdit)
        assert(&snapshot != &config);
    ++writes;
    assert(writeBackend);
    return writeBackend(snapshot);
}

bool loadConfiguration(const char *filename, Configuration &target)
{
    assert(strcmp(filename, "/default.cfg") == 0);
    assert(!mock::ownsDataLock);
    ++loads;
    assert(loadBackend);
    return loadBackend(target);
}

struct RadioLock
{
    bool owns;
    ~RadioLock() { unlock(); }
    explicit operator bool() const { return owns; }
    void unlock()
    {
        if (owns)
        {
            assert(radioLocked && !mock::ownsDataLock);
            owns = false;
            radioLocked = false;
        }
    }
};

static RadioLock APRS_tryRadioConfig()
{
    assert(!mock::ownsDataLock && !radioLocked);
    radioLocked = radioAvailable;
    return {radioAvailable};
}

static bool APRS_rf2TxBusy() { return rf2TxBusy; }
static bool APRS_init(Configuration *cfg)
{
    assert(cfg == &config);
    assert(radioLocked && !mock::ownsDataLock);
    ++radioInits;
    return radioBackend();
}
static bool APRS_init2(Configuration *cfg) { return APRS_init(cfg); }

static void gnssStartTask()
{
    assert(!mock::ownsDataLock);
    ++gnssStarts;
    // Simulate the on-demand UART enable writer.
    fw::settings::Edit edit;
    assert(edit);
    config.uart1_enable = true;
}

enum wifi_power_t : int8_t { WIFI_POWER_15dBm = 60 };
static unsigned wifiPowerCalls = 0, wifiApplyCalls = 0, brightnessCalls = 0;
static std::function<void()> wifiApplyBackend;
static wifi_power_t appliedWifiPower{};
static uint32_t appliedBrightness = 0;
struct WiFiDriver
{
    void setTxPower(wifi_power_t power)
    {
        assert(!mock::ownsDataLock);
        appliedWifiPower = power;
        ++wifiPowerCalls;
    }
};
static WiFiDriver WiFi;
static void wifiConfigApplyRequest()
{
    assert(!mock::ownsDataLock);
    assert(wifiApplyBackend);
    wifiApplyBackend();
    ++wifiApplyCalls;
}
static void ledcWrite(int channel, uint32_t brightness)
{
    assert(!mock::ownsDataLock && channel == 0);
    ++brightnessCalls;
    appliedBrightness = brightness;
}

static unsigned ntpCalls = 0;
static long ntpOffset = 0;
static std::string ntpHost;
static std::string fallbackHost;
static const char *retainedNtpHost = nullptr;
static std::atomic_flag applyingNtp = ATOMIC_FLAG_INIT;
static std::mutex ntpGateMutex;
static std::condition_variable ntpGate;
static bool holdNtp = false;
static bool waitingInNtp = false;
void configTime(long offset, int dst, const char *host, const char *fallback, const char *third)
{
    assert(!applyingNtp.test_and_set());
    assert(!mock::ownsDataLock);
    assert(dst == 0 && !third);
    // SNTP retains its server name pointer until reconfiguration.
    if (retainedNtpHost)
    {
        assert(retainedNtpHost != host);
        assert(!strcmp(retainedNtpHost, ntpHost.c_str()));
    }
    retainedNtpHost = host;
    ++ntpCalls;
    ntpOffset = offset;
    ntpHost = host;
    fallbackHost = fallback ? fallback : "";
    {
        std::unique_lock<std::mutex> lock(ntpGateMutex);
        if (holdNtp)
        {
            waitingInNtp = true;
            ntpGate.notify_all();
            ntpGate.wait(lock, [] { return !holdNtp; });
            waitingInNtp = false;
        }
    }
    std::this_thread::yield();
    applyingNtp.clear();
}

static void defaultConfig()
{
    assert(mock::ownsDataLock);
    config.tx_timeslot = 25;
}

static void log_d(const char *)
{
    assert(!mock::ownsDataLock);
}

static bool defaultSetting = false;
#include "login.h"
#include "sendSaveResult.inc"
#include "handleDefault.inc"

constexpr int HTTP_GET = 1, HTTP_POST = 2;
static struct
{
    int methods = 0;
    std::function<void(AsyncWebServerRequest *)> handler;
    void on(const char *path, int allowed, std::function<void(AsyncWebServerRequest *)> callback)
    {
        assert(!strcmp(path, "/default"));
        methods = allowed;
        handler = std::move(callback);
    }
} async_server;

static void registerDefaultRoute()
{
#include "defaultRoute.inc"
}

static void radio1(AsyncWebServerRequest *request)
{
    bool radioEnable = false, ax25Enable = false, rxBoost = false, cadEnable = false;
#include "commitRadio.inc"
}

static void radio2(AsyncWebServerRequest *request)
{
    bool radioEnable1 = false, ax25Enable1 = false, rxBoost1 = false, cadEnable1 = false;
#include "commitRadio1.inc"
}

static void wifiAP(AsyncWebServerRequest *request)
{
#include "commitWiFiAP.inc"
}

static void wifiClient(AsyncWebServerRequest *request)
{
#include "commitWiFiClient.inc"
}

static void display(AsyncWebServerRequest *request)
{
#pragma GCC diagnostic push
// Existing firmware checks an unsigned display delay against zero.
#pragma GCC diagnostic ignored "-Wtype-limits"
#include "commitDISP.inc"
#pragma GCC diagnostic pop
}

static void logging(AsyncWebServerRequest *request)
{
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-variable"
#include "commitLOG.inc"
#pragma GCC diagnostic pop
}

static void gnss(AsyncWebServerRequest *request)
{
#include "commitGNSS.inc"
}

static void timeZone(AsyncWebServerRequest *request)
{
#include "updateTimeZone.inc"
}

static void timeNtp(AsyncWebServerRequest *request)
{
#include "updateTimeNtp.inc"
}

static void factory(AsyncWebServerRequest *request)
{
#include "Factory.inc"
}

static void reload(AsyncWebServerRequest *request)
{
#include "LoadCFG.inc"
}

[[maybe_unused]] static char *allocateStringMemory(size_t size)
{
    assert(!mock::ownsDataLock);
    return static_cast<char *>(std::malloc(size));
}

static void testDigiTelemetry()
{
    AsyncWebServerRequest args{{"sensorCH2", "4"}, {"param2", "Voltage"},
                               {"unit2", "V"}, {"precision2", "3"},
                               {"offset2", "1.5"}, {"eqns2b", "-2.25"}};
    auto *request = &args;
    fw::settings::Edit edit;
    assert(edit);
    for (size_t i = 0; i < request->args(); ++i)
    {
#include "digiTelemetry.inc"
    }
    assert(config.digi_tlm_sensor[2] == 4);
    assert(!strcmp(config.digi_tlm_PARM[2], "Voltage"));
    assert(!strcmp(config.digi_tlm_UNIT[2], "V"));
    assert(config.digi_tlm_precision[2] == 3);
    assert(config.digi_tlm_offset[2] == 1.5f);
    assert(config.digi_tlm_EQNS[2][1] == -2.25f);
}

static void expect(const AsyncWebServerRequest &request, int status, const char *body)
{
    if (request.status != status || request.body != body)
    {
        fprintf(stderr, "Expected HTTP %d %s, received %d %s\n",
                status, body, request.status, request.body.c_str());
        std::abort();
    }
    assert(request.writesWhenSent == writes);
}

static void testFactory()
{
    const unsigned before = writes;
    AsyncWebServerRequest defaults{{"Factory", ""}};
    factory(&defaults);
    expect(defaults, 200, "OK");
    assert(config.tx_timeslot == 25 && writes == before);

    // A link or an image on another page can only send GET.
    registerDefaultRoute();
    assert(async_server.methods == HTTP_POST);

    config.tx_timeslot = 80;
    AsyncWebServerRequest stranger{};
    stranger.loggedIn = false;
    async_server.handler(&stranger);
    expect(stranger, 401, "");
    assert(config.tx_timeslot == 80 && writes == before && !defaultSetting);

    AsyncWebServerRequest defaultRoute{};
    async_server.handler(&defaultRoute);
    expect(defaultRoute, 200, "OK");
    assert(config.tx_timeslot == 25 && writes == before && !defaultSetting);
}

static void testRadioSaveFailure()
{
    radioBackend = [] { return true; };
    writeBackend = [](const Configuration &) { return false; };
    AsyncWebServerRequest request{{"commitRadio", ""}, {"radioEnable", "OK"}};
    radio1(&request);
    expect(request, 200, "FAIL_RF1");
    assert(config.rf.en && writes == 1 && radioInits == 1);
}

static void testRadio()
{
    for (bool second : {false, true})
    {
        const auto handle = second ? radio2 : radio1;
        const char *commit = second ? "commitRadio1" : "commitRadio";
        const char *enable = second ? "radioEnable1" : "radioEnable";
        const char *pa = second ? "rf1_pa" : "rf_pa";
        const char *maxPower = second ? "rf1_max_power" : "rf_max_power";
        const char *ok = second ? "OK_RF2" : "OK_RF1";
        const char *fail = second ? "FAIL_RF2" : "FAIL_RF1";
        const unsigned before = writes;
        const unsigned beforeInits = radioInits;
        radioAvailable = false;
        AsyncWebServerRequest locked{{commit, ""}};
        handle(&locked);
        expect(locked, 200, fail);
        assert(writes == before && radioInits == beforeInits);
        radioAvailable = true;
        (second ? rf2TxBusy : ax25_stateTx) = true;
        AsyncWebServerRequest busy{{commit, ""}};
        handle(&busy);
        expect(busy, 200, fail);
        (second ? rf2TxBusy : ax25_stateTx) = false;

        radioBackend = [] { return false; };
        AsyncWebServerRequest initFail{{commit, ""}, {enable, "OK"}, {pa, "10"}, {maxPower, "3"}};
        handle(&initFail);
        expect(initFail, 200, fail);
        assert(writes == before && radioInits == beforeInits + 1);
        assert(second ? config.rf1.en : config.rf.en);
        assert((second ? config.rf1.max_power : config.rf.max_power) == 11);

        radioBackend = [] {
            // Revision is captured after hardware application finishes.
            fw::settings::Edit edit;
            assert(edit);
            config.tx_timeslot = 42;
            return true;
        };
        writeBackend = [second](const Configuration &snapshot) {
            assert(snapshot.tx_timeslot == 42);
            assert((second ? snapshot.rf1.pa : snapshot.rf.pa) == 15);
            assert((second ? snapshot.rf1.max_power : snapshot.rf.max_power) == 16);
            return true;
        };
        AsyncWebServerRequest success{{commit, ""}, {enable, "OK"}, {pa, "15"}, {maxPower, "5"}};
        handle(&success);
        expect(success, 200, ok);

        writeBackend = [](const Configuration &) { return false; };
        AsyncWebServerRequest saveFail{{commit, ""}};
        handle(&saveFail);
        expect(saveFail, 200, fail);
        assert(writes == before + 2);

        const fw::settings::Pause pause;
        assert(pause);
        AsyncWebServerRequest slotBusy{{commit, ""}};
        handle(&slotBusy);
        expect(slotBusy, 200, fail);
        assert(writes == before + 2);
    }
}

static void testWifiClientAndDisplay()
{
    config.wifi_sta[0].enable = true;
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.wifi_mode & WIFI_STA_FIX);
        assert(!snapshot.wifi_sta[0].enable && snapshot.wifi_sta[1].enable);
        assert(!strcmp(snapshot.wifi_sta[1].wifi_ssid, "Station"));
        assert(snapshot.wifi_power == 60 && appliedWifiPower == WIFI_POWER_15dBm);
        assert(wifiApplyCalls == 0 && wifiPowerCalls == 1);
        return true;
    };
    AsyncWebServerRequest station{{"commitWiFiClient", ""}, {"wificlient", "OK"},
                                  {"wifiStation1", "OK"}, {"wifi_ssid1", "Station"}, {"wifi_pwr", "60"}};
    wifiApplyBackend = [&] { expect(station, 200, "Setup completed successfully"); };
    wifiClient(&station);
    expect(station, 200, "Setup completed successfully");
    assert(wifiApplyCalls == 1);

    writeBackend = [](const Configuration &) {
        assert(wifiApplyCalls == 1);
        return false;
    };
    AsyncWebServerRequest stationFailed{{"commitWiFiClient", ""}};
    wifiApplyBackend = [&] { expect(stationFailed, 501, "Save config failed."); };
    wifiClient(&stationFailed);
    expect(stationFailed, 501, "Save config failed.");
    assert(wifiApplyCalls == 2);

    {
        const fw::settings::Pause pause;
        assert(pause);
        AsyncWebServerRequest stationBusy{{"commitWiFiClient", ""}};
        wifiApplyBackend = [&] { expect(stationBusy, 501, "Save config failed."); };
        wifiClient(&stationBusy);
        expect(stationBusy, 501, "Save config failed.");
    }
    assert(wifiApplyCalls == 3 && wifiPowerCalls == 1);
    wifiApplyBackend = {};

    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.disp_brightness == 128 && appliedBrightness == 128);
        assert(snapshot.dispFilter == FILTER_MESSAGE && brightnessCalls == 1);
        return true;
    };
    AsyncWebServerRequest lcd{{"commitDISP", ""}, {"dispBright", "128"}, {"filterMessage", "OK"}};
    display(&lcd);
    expect(lcd, 200, "Setup completed successfully");

    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.disp_brightness == 128 && brightnessCalls == 1);
        assert(snapshot.dispFilter == 0);
        return true;
    };
    AsyncWebServerRequest omitted{{"commitDISP", ""}};
    display(&omitted);
    expect(omitted, 200, "Setup completed successfully");
}

static void testLogBits()
{
    writeBackend = [](const Configuration &) { return true; };
    // An omitted checkbox clears its bit; a bit without one is kept.
    config.log = LOG_STATUS | LOG_IGATE | LOG_FLASH | 1 << 9;
    AsyncWebServerRequest off{{"commitLOG", ""}, {"logTracker", "OK"}};
    logging(&off);
    expect(off, 200, "Setup completed successfully");
    assert(config.log == (LOG_STATUS | LOG_TRACKER | 1 << 9));

    AsyncWebServerRequest on{{"commitLOG", ""}, {"logWeather", "OK"}, {"logFlash", "OK"}};
    logging(&on);
    expect(on, 200, "Setup completed successfully");
    assert(config.log == (LOG_STATUS | LOG_WX | LOG_FLASH | 1 << 9));
}

static void testResponseAfterWorkerSave()
{
    std::atomic<bool> finished{false};
    const unsigned before = writes;
    AsyncWebServerRequest request{{"commitWiFiAP", ""}, {"wifiAP", "OK"}, {"wifi_ssidAP", "Original"}};
    writeBackend = [&](const Configuration &snapshot) {
        assert(!finished && !strcmp(snapshot.wifi_ap_ssid, "Original"));
        {
            fw::settings::Edit edit;
            assert(edit);
            strcpy(config.wifi_ap_ssid, "Concurrent");
        }
        assert(!strcmp(snapshot.wifi_ap_ssid, "Original"));
        return true;
    };
    std::thread callback([&] {
        wifiAP(&request);
        finished = true;
    });
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(!finished && writes == before);
    fw::settings::service();
    callback.join();
    assert(finished && writes == before + 1);
    expect(request, 200, "Setup completed successfully");
    assert(!strcmp(config.wifi_ap_ssid, "Concurrent"));
}

static void testWifiAP()
{
    const unsigned before = writes;
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.wifi_mode & WIFI_AP_FIX);
        assert(!strcmp(snapshot.wifi_ap_ssid, "Field station"));
        return true;
    };
    AsyncWebServerRequest request{{"commitWiFiAP", ""}, {"wifiAP", "OK"}, {"wifi_ssidAP", "Field station"}};
    wifiAP(&request);
    expect(request, 200, "Setup completed successfully");
    assert(writes == before + 1);

    writeBackend = [](const Configuration &snapshot) {
        assert(!(snapshot.wifi_mode & WIFI_AP_FIX));
        return false;
    };
    AsyncWebServerRequest failed{{"commitWiFiAP", ""}};
    wifiAP(&failed);
    expect(failed, 501, "Save config failed.");
    assert(writes == before + 2);

    {
        const fw::settings::Pause pause;
        assert(pause);
        AsyncWebServerRequest paused{{"commitWiFiAP", ""}, {"wifiAP", "OK"}};
        wifiAP(&paused);
        expect(paused, 501, "Save config failed.");
        assert(config.wifi_mode & WIFI_AP_FIX);
        assert(writes == before + 2);
    }
}

static void testGnss()
{
    const unsigned before = writes;
    config.uart1_enable = false;
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.gnss_enable && snapshot.uart1_enable);
        return true;
    };
    AsyncWebServerRequest request{{"commitGNSS", ""}, {"Enable", "OK"}};
    gnss(&request);
    expect(request, 200, "Setup completed successfully");
    assert(writes == before + 1 && gnssStarts == 1);
}

static void testTime()
{
    strcpy(config.ntp_host, "old.ntp");
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.timeZone == 7);
        assert(ntpOffset == 25200 && ntpHost == "old.ntp");
        return true;
    };
    AsyncWebServerRequest zone{{"updateTimeZone", ""}, {"SetTimeZone", "7"}};
    timeZone(&zone);
    expect(zone, 200, "Setup completed successfully");
    assert(!strcmp(retainedNtpHost, "old.ntp"));
    assert(fallbackHost.empty());
    writeBackend = [](const Configuration &snapshot) {
        assert(!strcmp(snapshot.ntp_host, "new.ntp"));
        assert(ntpOffset == 25200 && ntpHost == "new.ntp");
        return true;
    };
    AsyncWebServerRequest ntp{{"updateTimeNtp", ""}, {"SetTimeNtp", "new.ntp"}};
    timeNtp(&ntp);
    expect(ntp, 200, "Setup completed successfully");
    assert(!strcmp(retainedNtpHost, "new.ntp"));
    assert(ntpCalls == 2 && fallbackHost.empty());

    fw::network::applyConfiguredNtp(true);
    assert(ntpCalls == 3 && ntpOffset == 25200 && ntpHost == "new.ntp");
    assert(fallbackHost == "44.63.31.199");
    assert(!strcmp(retainedNtpHost, "new.ntp"));

    std::thread web([] {
        for (int i = 0; i < 10; ++i)
            fw::network::applyConfiguredNtp(false);
    });
    std::thread network([] {
        for (int i = 0; i < 10; ++i)
            fw::network::applyConfiguredNtp(true);
    });
    web.join();
    network.join();
    assert(ntpCalls == 23 && !strcmp(retainedNtpHost, ntpHost.c_str()));
}

static void testQueuedNtpUsesLatestSettings()
{
    {
        std::lock_guard<std::mutex> lock(ntpGateMutex);
        holdNtp = true;
    }
    std::thread first([] { fw::network::applyConfiguredNtp(true); });
    {
        std::unique_lock<std::mutex> lock(ntpGateMutex);
        ntpGate.wait(lock, [] { return waitingInNtp; });
    }
    std::thread second([] { fw::network::applyConfiguredNtp(true); });
    {
        auto mutex = mock::secondaryMutex;
        assert(mutex);
        std::unique_lock<std::mutex> lock(mutex->mutex);
        mutex->changed.wait(lock, [&] { return mutex->infiniteWaiting; });
    }
    // Change settings while the second call waits for ownership of SNTP.
    {
        fw::settings::Edit edit;
        assert(edit);
        config.timeZone = -5;
        strcpy(config.ntp_host, "latest.ntp");
    }
    {
        std::lock_guard<std::mutex> lock(ntpGateMutex);
        holdNtp = false;
        ntpGate.notify_all();
    }
    first.join();
    second.join();
    assert(ntpHost == "latest.ntp" && ntpOffset == -18000);
}

static void testReload()
{
    const unsigned before = writes;
    config.timeZone = 7;
    config.tx_timeslot = 12;
    loadBackend = [](Configuration &target) {
        assert(&target != &config);
        assert(target.timeZone == 7 && target.tx_timeslot == 12);
        assert(!fw::settings::save());
        assert(!fw::settings::pauseIfIdle());
        fw::settings::service();
        target.tx_timeslot = 31;
        assert(config.tx_timeslot == 12);
        return true;
    };
    AsyncWebServerRequest loaded{{"LoadCFG", ""}};
    reload(&loaded);
    expect(loaded, 200, "OK");
#ifdef BOARD_HAS_PSRAM
    assert(psramAlignment == alignof(Configuration));
#else
    assert(internalAlignment == alignof(Configuration));
#endif
    assert(config.timeZone == 7 && config.tx_timeslot == 31 && writes == before);

    loadBackend = [](Configuration &target) {
        target.tx_timeslot = 99;
        return false;
    };
    AsyncWebServerRequest failed{{"LoadCFG", ""}};
    reload(&failed);
    expect(failed, 501, "Load config failed.");
    assert(config.tx_timeslot == 31);

    loadBackend = [](Configuration &target) {
        target.tx_timeslot = 111;
        // A different task edits the live config during file I/O.
        std::thread writer([] {
            fw::settings::Edit edit;
            assert(edit);
            config.tx_timeslot = 55;
        });
        writer.join();
        return true;
    };
    AsyncWebServerRequest conflict{{"LoadCFG", ""}};
    reload(&conflict);
    expect(conflict, 503, "Device busy, please reload");
    assert(config.tx_timeslot == 55);

    loadBackend = [](Configuration &target) {
        fw::settings::Edit readOnly;
        assert(readOnly);
        target.tx_timeslot = 88;
        return true;
    };
    AsyncWebServerRequest conservative{{"LoadCFG", ""}};
    reload(&conservative);
    expect(conservative, 503, "Device busy, please reload");
    assert(config.tx_timeslot == 55);

    const unsigned beforeLoads = loads;
    {
        const fw::settings::Pause pause;
        assert(pause);
        AsyncWebServerRequest busy{{"LoadCFG", ""}};
        reload(&busy);
        expect(busy, 503, "Device busy, please reload");
        assert(loads == beforeLoads);
    }

    failPsram = failInternal = true;
    AsyncWebServerRequest noMemory{{"LoadCFG", ""}};
    reload(&noMemory);
    expect(noMemory, 501, "Load config failed.");
    assert(loads == beforeLoads);
    failInternal = false;

    // With PSRAM unavailable, the reload uses an equally aligned internal
    // allocation and frees it on exit.
    const unsigned beforeInternal = internalAllocations;
    loadBackend = [](Configuration &target) {
        assert(target.tx_timeslot == 55);
        return true;
    };
    AsyncWebServerRequest fallback{{"LoadCFG", ""}};
    reload(&fallback);
    expect(fallback, 200, "OK");
    assert(internalAlignment == alignof(Configuration));
    assert(internalAllocations == beforeInternal + 1);
    failPsram = false;

    // Every reload exit returns the save slot to its previous usable state.
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.tx_timeslot == 55);
        return true;
    };
    assert(fw::settings::save());
    assert(writes == before + 1);
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    AsyncWebServerRequest ordinary{{"commitWiFiAP", ""}, {"wifiAP", "OK"}};
    checkIndexTypes(&ordinary);
    assert(isValidNumber("-12.25") && isValidNumber("1hz") && !isValidNumber("abc"));
    mock::failMutex = !strcmp(argv[1], "no_mutex");
    failInternal = failPsram = !strcmp(argv[1], "no_slot");
    if (mock::failMutex || failInternal)
    {
        assert(!fw::settings::initialize());
        AsyncWebServerRequest request{{"commitWiFiAP", ""}, {"wifiAP", "OK"}};
        wifiAP(&request);
        expect(request, 501, "Save config failed.");
        assert(bool(config.wifi_mode & WIFI_AP_FIX) == !mock::failMutex);
        AsyncWebServerRequest load{{"LoadCFG", ""}};
        reload(&load);
        expect(load, 501, "Load config failed.");
        assert(loads == 0 && writes == 0);
        if (mock::failMutex)
        {
            AsyncWebServerRequest defaults{{"Factory", ""}};
            factory(&defaults);
            expect(defaults, 503, "Device busy, please reload");
            AsyncWebServerRequest defaultRoute{};
            handle_default(&defaultRoute);
            expect(defaultRoute, 503, "Device busy, please reload");
            assert(!defaultSetting);
        }
        else
            testFactory();
    }
    else
    {
        assert(fw::settings::initialize());
        testFactory();
        testRadioSaveFailure();
        enforceEdit = true;
        testRadio();
        testWifiAP();
        testWifiClientAndDisplay();
        testLogBits();
        testResponseAfterWorkerSave();
        testGnss();
        testDigiTelemetry();
        testTime();
        testQueuedNtpUsesLatestSettings();
        testReload();
    }
    printf("Web config submit tests passed, SOC_UART_NUM=%d, %s, config=%zu bytes\n",
           SOC_UART_NUM, argv[1], sizeof(Configuration));
}
