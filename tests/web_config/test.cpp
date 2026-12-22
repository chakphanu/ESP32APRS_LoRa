#include "secret_field.h"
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
static unsigned writes = 0;
static unsigned loads = 0;
static std::function<bool(const Configuration &)> writeBackend;
static std::function<bool(Configuration &)> loadBackend;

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
        assert(!mock::ownsDataLock);
        assert(!strcmp(type, "text/html"));
        assert(status == 0);
        status = code;
        body = message;
        writesWhenSent = writes;
    }
};

// The rules for the text are in tests/web_forms. Here it counts which value goes
// where, and that the lock is held.
bool fw::web::takeSecret(AsyncWebServerRequest *request, const char *name, char *stored, size_t size)
{
    assert(mock::ownsDataLock);
    for (const auto &arg : request->arguments)
        if (arg.first == name)
            strlcpy(stored, arg.second.c_str(), size);
    return true;
}

static void checkIndexTypes(AsyncWebServerRequest *request)
{
#include "indexTypes.inc"
}

bool saveConfiguration(const char *filename, const Configuration &snapshot)
{
    assert(strcmp(filename, "/default.cfg") == 0);
    assert(!mock::ownsDataLock);
    if (enforceEdit)
        assert(&snapshot != &config);
    ++writes;
    assert(writeBackend);
    return writeBackend(snapshot);
}

bool loadConfiguration(const char *filename, Configuration &target, bool *)
{
    assert(strcmp(filename, "/default.cfg") == 0);
    assert(!mock::ownsDataLock);
    ++loads;
    assert(loadBackend);
    return loadBackend(target);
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

#include "login.h"
#include "sendSaveResult.inc"

// The shortest form that saves.
static uint16_t sentSlot = 0;
static void slotForm(AsyncWebServerRequest *request)
{
    fw::settings::Edit edit;
    if (!edit)
        return sendSaveResult(request, false);
    config.tx_timeslot = sentSlot;
    sendSaveResult(request, edit.save());
}

// What the settings API does with a changed clock.
static bool saveClock(float zone, const char *host)
{
    {
        fw::settings::Edit edit;
        assert(edit);
        config.timeZone = zone;
        strlcpy(config.ntp_host, host, sizeof(config.ntp_host));
    }
    const bool saved = fw::settings::save();
    fw::network::applyConfiguredNtp(false);
    return saved;
}

[[maybe_unused]] static char *allocateStringMemory(size_t size)
{
    assert(!mock::ownsDataLock);
    return static_cast<char *>(std::malloc(size));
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

static void testResponseAfterWorkerSave()
{
    std::atomic<bool> finished{false};
    const unsigned before = writes;
    AsyncWebServerRequest request{};
    writeBackend = [&](const Configuration &snapshot) {
        assert(!finished && snapshot.tx_timeslot == 41);
        {
            fw::settings::Edit edit;
            assert(edit);
            config.tx_timeslot = 42;
        }
        assert(snapshot.tx_timeslot == 41);
        return true;
    };
    sentSlot = 41;
    std::thread callback([&] {
        slotForm(&request);
        finished = true;
    });
    mock::waitFor(&StaticSemaphore_t::finiteWaiting);
    assert(!finished && writes == before);
    fw::settings::service();
    callback.join();
    assert(finished && writes == before + 1);
    expect(request, 200, "Setup completed successfully");
    assert(config.tx_timeslot == 42);
}

static void testSaveResult()
{
    const unsigned before = writes;
    sentSlot = 12;
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.tx_timeslot == 12);
        return false;
    };
    AsyncWebServerRequest failed{};
    slotForm(&failed);
    expect(failed, 501, "Save config failed.");
    assert(writes == before + 1);

    const fw::settings::Pause pause;
    assert(pause);
    sentSlot = 13;
    AsyncWebServerRequest paused{};
    slotForm(&paused);
    expect(paused, 501, "Save config failed.");
    assert(config.tx_timeslot == 13 && writes == before + 1);
}

static void testTime()
{
    strcpy(config.ntp_host, "old.ntp");
    writeBackend = [](const Configuration &snapshot) {
        assert(snapshot.timeZone == 7 && !strcmp(snapshot.ntp_host, "old.ntp") && !ntpCalls);
        return true;
    };
    assert(saveClock(7, "old.ntp") && ntpOffset == 25200);
    assert(!strcmp(retainedNtpHost, "old.ntp") && fallbackHost.empty());
    writeBackend = [](const Configuration &snapshot) {
        assert(!strcmp(snapshot.ntp_host, "new.ntp") && ntpHost == "old.ntp");
        return true;
    };
    assert(saveClock(7, "new.ntp") && ntpOffset == 25200);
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
    assert(fw::settings::reload() == fw::settings::ReloadResult::Loaded);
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
    assert(fw::settings::reload() == fw::settings::ReloadResult::Failed);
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
    assert(fw::settings::reload() == fw::settings::ReloadResult::Busy);
    assert(config.tx_timeslot == 55);

    loadBackend = [](Configuration &target) {
        fw::settings::Edit readOnly;
        assert(readOnly);
        target.tx_timeslot = 88;
        return true;
    };
    assert(fw::settings::reload() == fw::settings::ReloadResult::Busy);
    assert(config.tx_timeslot == 55);

    const unsigned beforeLoads = loads;
    {
        const fw::settings::Pause pause;
        assert(pause);
        assert(fw::settings::reload() == fw::settings::ReloadResult::Busy);
        assert(loads == beforeLoads);
    }

    failPsram = failInternal = true;
    assert(fw::settings::reload() == fw::settings::ReloadResult::Failed);
    assert(loads == beforeLoads);
    failInternal = false;

    // With PSRAM unavailable, the reload uses an equally aligned internal
    // allocation and frees it on exit.
    const unsigned beforeInternal = internalAllocations;
    loadBackend = [](Configuration &target) {
        assert(target.tx_timeslot == 55);
        return true;
    };
    assert(fw::settings::reload() == fw::settings::ReloadResult::Loaded);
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
    AsyncWebServerRequest ordinary{};
    checkIndexTypes(&ordinary);
    assert(isValidNumber("-12.25") && isValidNumber("1hz") && !isValidNumber("abc"));
    mock::failMutex = !strcmp(argv[1], "no_mutex");
    failInternal = failPsram = !strcmp(argv[1], "no_slot");
    if (mock::failMutex || failInternal)
    {
        assert(!fw::settings::initialize());
        AsyncWebServerRequest request{};
        config.tx_timeslot = 1;
        sentSlot = 2;
        slotForm(&request);
        expect(request, 501, "Save config failed.");
        assert(config.tx_timeslot == (mock::failMutex ? 1 : 2));
        assert(fw::settings::reload() == fw::settings::ReloadResult::Failed);
        assert(loads == 0 && writes == 0);
    }
    else
    {
        assert(fw::settings::initialize());
        enforceEdit = true;
        testSaveResult();
        testResponseAfterWorkerSave();
        testTime();
        testQueuedNtpUsesLatestSettings();
        testReload();
    }
    printf("Web config submit tests passed, SOC_UART_NUM=%d, %s, config=%zu bytes\n",
           SOC_UART_NUM, argv[1], sizeof(Configuration));
}
