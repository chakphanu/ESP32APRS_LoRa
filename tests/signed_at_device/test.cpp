#include "config.h"
#include "config_persistence.h"
#include "esp_timer.h"
#include "app/firmware_update.h"
#include "handleATCommand.h"
#include "nvs.h"
#include "signed_at.h"

#include <atomic>
#include <cassert>
#include <cstdlib>
#include <ctime>
#include <vector>

using namespace fw::signed_at;
using fw::CommandMode;
using Taken = Receiver::Taken;

struct Signed
{
    const char *sender, *device, *commands;
    std::vector<std::string> parts;
};
#include "cases.inc"

// ---- The device ----
Configuration config;
std::atomic<bool> ax25_stateTx{false};
volatile bool systemRebootPending = false;
static uint32_t now = 1000;
static std::vector<std::string> sent, commandsRun;
static unsigned restarts = 0; // By the timer.

uint32_t millis() { return now; }
bool txIdle() { return true; }
void wifiConfigApplyRequest() {}
void esp_restart() { ++restarts; }
void systemRestart(const char *) { assert(!"The session has restarted the device"); }
esp_err_t esp_efuse_mac_get_default(uint8_t *mac)
{
    const uint8_t id[] = {0x00, 0x00, 0xA1, 0xB2, 0xC3, 0xD4}; // N0CALL-10 in cases.py
    memcpy(mac, id, sizeof(id));
    return ESP_OK;
}
bool sendAPRSMessage(const char *to, const char *text, bool encrypt)
{
    assert(!encrypt);
    sent.push_back(std::string(to) + " " + text);
    return true;
}
void sendAPRSMessageOnce(const char *to, const char *text) { sendAPRSMessage(to, text, false); }
std::string handleATCommand(std::string command, AtSource source, size_t)
{
    assert(source == AtSource::Message);
    commandsRun.push_back(command);
    if (command == "AT+RF_FREQ=433.775")
        config.frequency = 433775;
    return "OK";
}

namespace fw::settings {
static bool locked = false, writable = true, writing = false;
static Configuration flash, captured;
Edit::Edit() : locked_(true) {}
Edit::~Edit() {}
bool Edit::save()
{
    if (locked || !writable)
        return false;
    flash = config;
    return true;
}
bool lockIfSaved() { return locked = !memcmp(&flash, &config, sizeof(config)); }
bool savesLocked() { return locked; }
void unlockSaves() { locked = false; }
bool settingsUntouched() { return !memcmp(&flash, &config, sizeof(config)); }
bool captureSettings()
{
    captured = config;
    return true;
}
bool saveAndUnlock()
{
    flash = captured;
    locked = false;
    return true;
}
bool stopWrites() { return !writing; }
} // namespace fw::settings

static bool updating = false;
bool fw::updateRuns() { return updating; }

static std::vector<uint8_t> stored;
static bool readable = true;
esp_err_t nvs_open(const char *, nvs_open_mode_t mode, nvs_handle_t *)
{
    return !readable ? ESP_FAIL : mode == NVS_READONLY && stored.empty() ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *out, size_t *size)
{
    assert(*size >= stored.size());
    *size = stored.size();
    memcpy(out, stored.data(), stored.size());
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t, const char *, const void *value, size_t size)
{
    const auto *bytes = static_cast<const uint8_t *>(value);
    stored.assign(bytes, bytes + size);
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
void nvs_close(nvs_handle_t) {}

struct FakeTimer
{
    esp_timer_create_args_t args{};
    bool runs = false;
    uint32_t at = 0;
} static timer;
esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
    timer.args = *args;
    *out = &timer;
    return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t handle, uint64_t us)
{
    assert(handle == &timer && !timer.runs);
    timer.runs = true;
    timer.at = now + us / 1000;
    return ESP_OK;
}
esp_err_t esp_timer_stop(esp_timer_handle_t)
{
    timer.runs = false;
    return ESP_OK;
}
// The timer task, late by some milliseconds.
static void expire(uint32_t late = 0)
{
    assert(timer.runs);
    timer.runs = false;
    now = timer.at + late;
    timer.args.callback(timer.args.arg);
}

// ---- The tests ----
static void pass(unsigned seconds)
{
    for (unsigned i = 0; i < 4 * seconds; ++i)
    {
        now += 250;
        service();
    }
}

static Taken offerAll(const std::vector<std::string> &parts)
{
    Taken last = Taken::Chat;
    for (const auto &part : parts)
        last = offer("N0CALL-7", part);
    return last;
}

// The messages in lines of whole packets.
static std::vector<std::string> messagesOf(const char *packets)
{
    std::vector<std::string> out;
    for (std::string all = packets; !all.empty(); all.erase(0, all.find('\n') == std::string::npos ? all.size() : all.find('\n') + 1))
    {
        const std::string line = all.substr(0, all.find('\n'));
        out.push_back(line.substr(line.find("::") + 12));
    }
    return out;
}

// Whoever knows the password can store a key, and everybody knows the factory one.
static void testPassword()
{
    for (const char *password : {"admin", ""})
    {
        strcpy(config.http_password, password);
        assert(uploadKey(smallKey) == Upload::FactoryPassword && stored.empty());
        for (const CommandMode mode : {CommandMode::Signed, CommandMode::Insecure})
            assert(setMode(mode, true) == Switched::FactoryPassword && config.message_commands == CommandMode::Off && !mayAllow());
        assert(setMode(CommandMode::Off) == Switched::Ok);
    }
    strcpy(config.http_password, "Admin");
    assert(uploadKey("SAT1:nonsense") == Upload::BadLine && stored.empty());
    readable = false;
    assert(uploadKey(smallKey) == Upload::FlashFailed && info().store == Info::Store::Failed);
    readable = true;
    assert(info().store == Info::Store::Empty && uploadKey(smallKey) == Upload::Ok);
    const Info now = info();
    assert(now.store == Info::Store::Ready && !strcmp(now.device, "0000A1B2C3D4") && now.total == 32 && strlen(now.keyId) == 8);
}

static void testSwitch()
{
    // A key alone changes nothing.
    assert(offerAll(one.parts) == Taken::Chat);
    pass(20);
    assert(commandsRun.empty() && sent.empty());

    assert(setMode(CommandMode::Insecure) == Switched::NotAgreed && config.message_commands == CommandMode::Off);
    fw::settings::writable = false;
    assert(setMode(CommandMode::Signed) == Switched::NotSaved);
    fw::settings::writable = true;
    assert(setMode(CommandMode::Signed) == Switched::Ok && fw::settings::flash.message_commands == CommandMode::Signed);
    assert(offerAll(one.parts) == Taken::Yes);
    pass(20);
    assert(commandsRun == std::vector<std::string>{"AT+DIGI_EN=1"} && sent == std::vector<std::string>{"N0CALL-7 #000 1/1 OK"});
    assert(info().next == 1 && offerAll(one.parts) == Taken::Chat); // Used up.
    pass(20);
    assert(commandsRun.size() == 1 && sent.size() == 1);
}

static void startTrial()
{
    sent.clear();
    assert(offerAll(messagesOf(trialPackets)) == Taken::Yes);
    pass(10);
    assert(sent.size() == 2 && sent[1] == "N0CALL-7 #001 1/1 OK" && config.frequency == 433775);
    assert(info().trial.phase == Phase::OnTrial && fw::settings::locked && timer.runs);
}

// The end of a trial restarts the device, which would break a firmware update.
static void testUpdate()
{
    assert(uploadKey(lossKey) == Upload::Ok && setMode(CommandMode::Signed) == Switched::Ok);
    updating = true;
    assert(offerAll(messagesOf(trialPackets)) == Taken::Yes);
    pass(10);
    assert(sent == std::vector<std::string>{"N0CALL-7 #001 NOT STARTED, FIRMWARE UPDATE RUNS"});
    assert(!fw::settings::locked && !timer.runs && commandsRun.empty() && info().trial.phase == Phase::Idle);
}

static void testTrial()
{
    assert(uploadKey(lossKey) == Upload::Ok);
    startTrial();
    // Another mode would end what the owner still has to confirm.
    for (const CommandMode mode : {CommandMode::Off, CommandMode::Insecure})
        assert(setMode(mode, true) == Switched::OnTrial && config.message_commands == CommandMode::Signed);

    // The task hangs. The timer lets a write end, and a restart follows.
    fw::settings::writing = true;
    expire();
    assert(!restarts && timer.runs && timer.at == now + 1000);
    fw::settings::writing = false;
    expire();
    assert(restarts == 1 && systemRebootPending);
    restarts = 0;
    // A write that never ends does not help it.
    fw::settings::writing = true;
    timer.runs = true;
    timer.at = now + 1000;
    for (unsigned i = 0; !restarts && i < 100; ++i)
    {
        if (!timer.runs)
            break;
        expire();
    }
    assert(restarts == 1);
}

// The next owner of the device stores no key. The one of the former owner must not work.
static void testForget()
{
    assert(forgetKey() && stored.empty()); // Nothing to forget, and nothing is written.
    assert(uploadKey(lossKey) == Upload::Ok && setMode(CommandMode::Signed) == Switched::Ok);
    readable = false;
    assert(!forgetKey() && info().store == Info::Store::Failed);
    readable = true;
    assert(forgetKey() && info().store == Info::Store::Empty && !info().total);
    assert(offerAll(messagesOf(trialPackets)) == Taken::Chat);
    pass(20);
    assert(commandsRun.empty() && sent.empty());

    // Used signatures stay used when the key comes back.
    assert(uploadKey(smallKey) == Upload::Ok && offerAll(one.parts) == Taken::Yes);
    pass(20);
    assert(commandsRun.size() == 1 && info().next == 1);
    assert(forgetKey() && forgetKey() && offerAll(one.parts) == Taken::Chat);
    assert(uploadKey(smallKey) == Upload::Ok && info().next == 1);
    assert(offerAll(one.parts) == Taken::Chat);
    pass(20);
    assert(commandsRun.size() == 1);
}

// Everything in RAM is new after a restart, so this runs in a second process.
static void testConfirmed()
{
    assert(uploadKey(lossKey) == Upload::Ok && setMode(CommandMode::Signed) == Switched::Ok);
    startTrial();
    // The device slept past the time. The task has its turn first.
    const uint32_t before = now;
    expire(100000);
    assert(!restarts && timer.runs && timer.at == now + hangLimit);
    now = before;
    assert(offer("N0CALL-7", trialConfirm) == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 #001 CONFIRMED" && fw::settings::flash.frequency == 433775 && !fw::settings::locked);
    // Also if the timer has just expired.
    assert(!timer.runs);
    timer.args.callback(timer.args.arg);
    assert(!restarts && !timer.runs && info().trial.phase == Phase::Idle);
}

int main(int argc, char **argv)
{
    // The batches have an expiry.
    assert(time(nullptr) > 1700000000);
    strcpy(config.http_password, "secret");
    if (argc > 1 && !strcmp(argv[1], "forget"))
        testForget();
    else if (argc > 1 && !strcmp(argv[1], "update"))
        testUpdate();
    else if (argc > 1)
        testConfirmed();
    else
    {
        testPassword();
        testSwitch();
        testTrial();
    }
    puts("Signed commands in the device passed");
}
