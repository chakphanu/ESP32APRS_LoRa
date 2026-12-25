#include "bus/uart.h"
#include "config.h"
#include "config/groups.h"
#include "config_persistence.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "app/firmware_update.h"
#include "at_command.h"
#include "nvs.h"
#include "radio/setup.h"
#include "settings/groups.h"
#include "owner_acts.h"
#include "signed_at.h"

#include <LibAPRSesp.h>
#include "radio/chip_settings.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cstdlib>
#include <ctime>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>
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
// The chips, and what the poll task finds out about them.
static RadioConfig chips[2] = {{true, 0}, {true, 0}};
static unsigned setups = 0;
// The rules of the radio page have their own tests; tests/radio_setup has a mix that waits.
extern const fw::settings::Group fw::settings::radioGroup{nullptr, 0, 0};
fw::settings::Issue fw::settings::check(const Group &, unsigned, const void *) { return Issue::None; }
static bool chipWorks = true, onAir = false, pollRuns = true;
static bool setUpChip(int i, const RadioConfig &wanted)
{
    chips[i] = wanted;
    ++setups;
    return chipWorks;
}
// The mock settings have only these three values.
fw::radio::RadioSettings fw::radio::chipSettings(const Configuration &c, uint8_t channel)
{
    const RadioConfig &stored = c.*storedRadio[channel - 1];
    RadioSettings settings;
    settings.enabled = stored.en;
    settings.freq = stored.freq;
    settings.power = stored.power;
    return settings;
}
bool APRS_init(uint8_t channel, const fw::radio::RadioSettings &settings)
{
    return setUpChip(channel - 1, {settings.enabled, static_cast<int>(settings.freq), settings.power});
}
bool APRS_txUnderWay(uint8_t) { return onAir; }
fw::radio::RadioStatus APRS_radioStatus(uint8_t)
{
    return {chipWorks ? fw::radio::LinkState::Listening : fw::radio::LinkState::Failed, false, chipWorks ? int16_t{0} : int16_t{-2}};
}
volatile bool systemRebootPending = false;
static uint32_t now = 1000;
static std::vector<std::string> sent, commandsRun;
static unsigned restarts = 0; // By the timer.

uint32_t millis() { return now; }
bool txIdle() { return true; }
void wifiConfigApplyRequest() {}
void esp_restart() { ++restarts; }
static bool mayRestart = false;
static std::string noted;
void noteRestart(const char *reason) { noted = reason; }
void systemRestart(const char *)
{
    assert(mayRestart);
    ++restarts;
}
static esp_reset_reason_t resetReason = ESP_RST_POWERON;
esp_reset_reason_t esp_reset_reason() { return resetReason; }
uint32_t esp_random() { return 0; }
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
    {
        fw::settings::Edit edit;
        config.rf.freq = 433775;
    }
    if (command.find("AT+DIGI_DELAY=") == 0)
    {
        fw::settings::Edit edit;
        config.digi_delay = atoi(command.c_str() + 14);
    }
    if (command == "AT+DIGI_BCN=9")
        return "ERR";
    if (command == "AT+SAVECONFIG" && !fw::settings::save())
        return "Failed to Save Configuration";
    return "OK";
}

namespace fw::settings {
static bool locked = false, writable = true, writing = false;
static Configuration flash, copies[3];
static bool copied[3], memoryLeft = true;
static uint32_t edits = 0;
uint32_t generation() { return edits; }
Edit::Edit() : locked_(true) { ++edits; }
Edit::Edit(bool) : locked_(true) {}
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
void unlockSaves() { locked = copied[1] = copied[2] = false; }
bool settingsUntouched() { return !memcmp(&flash, &config, sizeof(config)); }
bool copySettings(Copy to)
{
    copies[int(to)] = config;
    return copied[int(to)] = memoryLeft;
}
void dropCopy(Copy copy) { copied[int(copy)] = false; }
void moveCopy(Copy from, Copy to)
{
    copies[int(to)] = copies[int(from)];
    copied[int(to)] = std::exchange(copied[int(from)], false);
}
void restoreSettings(Copy from)
{
    Edit edit;
    if (copied[int(from)])
        config = copies[int(from)];
}
bool keepOrRestore(Copy before, bool (*good)(const Configuration &, const Configuration &, void *), void *context)
{
    if (!copied[int(before)] || good(copies[int(before)], config, context))
        return true;
    restoreSettings(before);
    return false;
}
unsigned checkChange(const Configuration &before, const Configuration &now, void (*found)(const Refused &, void *), void *context)
{
    static const Field delay{"delay", "ms", Kind::Number, 10, 65535, Whole, Store::I32, 0, 4};
    static const Group group{&delay, 1, 4};
    static const LiveGroup in{"digipeater", group, 0};
    if (now.digi_delay >= 10 || now.digi_delay == before.digi_delay)
        return 0;
    found({in, 0, delay, Issue::OutOfRange}, context);
    found({in, 0, delay, Issue::NotAnOption}, context); // Only the first one is told.
    return 2;
}
const char *issueName(Issue issue) { return issue == Issue::OutOfRange ? "out_of_range" : "another"; }
bool saveAndUnlock()
{
    assert(copied[int(Copy::Trial)]);
    flash = copies[int(Copy::Trial)];
    locked = false;
    return true;
}
bool save() { return Edit().save(); }
bool stopWrites() { return !writing; }
} // namespace fw::settings

static Stream console;
static bool consoleFree = true;
Stream *fw::bus::consoleStream() { return consoleFree ? &console : nullptr; }
static std::vector<std::string> logLines;
void logged(const char *line) { logLines.push_back(line); }

static std::vector<uint8_t> stored;
static int ordered = -1; // The mark of an ordered restart. -1: never written.
constexpr int unreadable = -2;
static bool readable = true;
esp_err_t nvs_open(const char *, nvs_open_mode_t mode, nvs_handle_t *)
{
    return !readable || (mode == NVS_READONLY && ordered == unreadable) ? ESP_FAIL : mode == NVS_READONLY && stored.empty() && ordered < 0 ? ESP_ERR_NVS_NOT_FOUND : ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t, const char *, void *out, size_t *size)
{
    if (stored.empty())
        return ESP_ERR_NVS_NOT_FOUND;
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
static bool flashWorks = true;
esp_err_t nvs_get_u8(nvs_handle_t, const char *, uint8_t *out)
{
    if (ordered < 0)
        return ESP_ERR_NVS_NOT_FOUND;
    *out = ordered;
    return ESP_OK;
}
esp_err_t nvs_set_u8(nvs_handle_t, const char *, uint8_t value)
{
    if (!flashWorks)
        return ESP_FAIL;
    ordered = value;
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
        // The poll task runs much more often.
        for (int step = 0; step < 25; ++step)
        {
            now += 10;
            if (pollRuns)
                fw::radio::followSettings();
        }
        service();
    }
}

static Taken offerAll(const std::vector<std::string> &parts)
{
    Taken last = Taken::Chat;
    for (const auto &part : parts)
        last = offer("N0CALL-7", part, "");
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
    assert(sent.size() == 2 && sent[1] == "N0CALL-7 #001 1/1 OK" && config.rf.freq == 433775);
    assert(info().trial.phase == Phase::OnTrial && fw::settings::locked && timer.runs);
}

// The end of a trial restarts the device, which would break a firmware update.
static void testUpdate()
{
    assert(uploadKey(lossKey) == Upload::Ok && setMode(CommandMode::Signed) == Switched::Ok);
    assert(fw::beginUpdate() == fw::UpdateStart::Ok);
    assert(offerAll(messagesOf(trialPackets)) == Taken::Yes);
    pass(10);
    assert(sent == std::vector<std::string>{"N0CALL-7 #001 NOT STARTED, FIRMWARE UPDATE RUNS"});
    assert(!fw::settings::locked && !timer.runs && commandsRun.empty() && info().trial.phase == Phase::Idle);

    // A restart is refused the same way, and what comes before it does not run either.
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    unsigned number = 0;
    for (const char *command : {"AT+RESET", "AT+RESTART", "AT+SAVECONFIG^AT+RESET"})
    {
        assert(offer("N0CALL-7", command, std::to_string(++number)) == Taken::Yes);
        pass(120);
        assert(sent.back() == "N0CALL-7 NOT DONE, FIRMWARE UPDATE RUNS" && commandsRun.empty());
    }
    // Everything else runs, and the refused restarts did not count.
    assert(offer("N0CALL-7", "AT+DIGI_BCN=1", "9") == Taken::Yes);
    pass(120);
    assert(commandsRun.size() == 1 && !restarts && fw::updateRuns());
    fw::endUpdate();
    mayRestart = true;
    assert(offer("N0CALL-7", "AT+RESET", "10") == Taken::Yes);
    pass(1);
    // No update begins while the answer leaves.
    assert(sent.back() == "N0CALL-7 1/1 RESTART" && !restarts && fw::beginUpdate() == fw::UpdateStart::Busy);
    pass(3);
    assert(restarts);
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
    assert(offer("N0CALL-7", trialConfirm, "") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 #001 CONFIRMED" && fw::settings::flash.rf.freq == 433775 && !fw::settings::locked);
    // Also if the timer has just expired.
    assert(!timer.runs);
    timer.args.callback(timer.args.arg);
    assert(!restarts && !timer.runs && info().trial.phase == Phase::Idle);
}

// The trial goes the way of every other writer, so the chip ends with what config holds.
static void testRadio()
{
    assert(uploadKey(lossKey) == Upload::Ok && setMode(CommandMode::Signed) == Switched::Ok);
    fw::radio::startRadios();
    assert(setups == 2);
    // Half of a batch never reaches a chip.
    config.message_commands = fw::settings::flash.message_commands = CommandMode::Insecure;
    assert(offer("K1ABC", "AT+RF_FREQ=433.775^AT+DIGI_BCN=9", "1") == Taken::Yes);
    pass(20);
    assert(sent.back() == "K1ABC NOT DONE, ERR: AT+DIGI_BCN=9" && commandsRun.size() == 2);
    assert(setups == 2 && config.rf.freq == 0 && chips[0].freq == 0 && !fw::settings::locked && !timer.runs && !fw::settings::copied[0]);
    config.message_commands = fw::settings::flash.message_commands = CommandMode::Signed;
    sent.clear();
    // The frame on air is not cut off, and the settings do not change meanwhile.
    onAir = true;
    assert(offerAll(messagesOf(trialPackets)) == Taken::Yes);
    pass(20);
    assert(info().trial.phase == Phase::Announced && config.rf.freq == 0 && setups == 2);
    onAir = false;
    // The commands have run, but the chip is not set up yet.
    pollRuns = false;
    pass(1);
    assert(info().trial.phase == Phase::Applying && config.rf.freq == 433775 && chips[0].freq == 0 && sent.size() == 1);
    // Somebody goes back to the old value at once.
    fw::radio::followSettings();
    now += 100;
    {
        fw::settings::Edit edit;
        config.rf.freq = 0;
    }
    pollRuns = true;
    pass(2);
    assert(info().trial.phase == Phase::OnTrial && chips[0].freq == config.rf.freq && !fw::radio::setupPending(1));
    // And once more to the new value, just before the confirmation at the last moment.
    pass(596);
    {
        fw::settings::Edit edit;
        config.rf.freq = 433775;
    }
    assert(offer("N0CALL-7", trialConfirm, "") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 #001 CONFIRMED" && fw::settings::flash.rf.freq == 433775);
    assert(chips[0].freq == 433775 && !fw::radio::setupPending(1) && setups == 3);
    // The chip refuses the settings: no trial, and a restart with the old ones.
    config = fw::settings::flash;
    chipWorks = false;
    mayRestart = true;
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    config.rf.freq = fw::settings::flash.rf.freq = 1;
    {
        fw::settings::Edit edit;
    }
    pass(2);
    assert(offer("N0CALL-7", "AT+RF_FREQ=433.775", "1") == Taken::Yes);
    pass(5);
    assert(sent.back() == "N0CALL-7 RADIO REFUSED THE SETTINGS" && fw::settings::flash.rf.freq == 1);
    pass(5);
    assert(restarts);
}

static void startPlainTrial(const char *number)
{
    assert(offer("K1ABC", "AT+RF_FREQ=433.775", number) == Taken::Yes);
    pass(10);
    assert(info().trial.phase == Phase::OnTrial && info().trial.source == Source::Plain && config.rf.freq == 433775 && fw::settings::locked);
}

// A stranger cannot keep the owner from a save or an update, and Off is Off at once.
static void testOwner(const char *how)
{
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    startPlainTrial("1");
    commandsRun.clear();
    const bool off = !strcmp(how, "off"), update = !strcmp(how, "update");
    if (off)
        assert(setMode(CommandMode::Off) == Switched::Ok && fw::settings::flash.message_commands == CommandMode::Off);
    else
    {
        const OwnerActs owner;
        assert(!fw::settings::savesLocked() && !fw::settings::copied[1] && info().trial.phase == Phase::Idle);
        if (update)
            assert(fw::beginUpdate() == fw::UpdateStart::Ok);
        else
        {
            fw::settings::Edit edit;
            config.digi_delay = 700;
            assert(edit.save());
        }
        // Nothing runs in between, not even what has arrived.
        offer("K1ABC", "AT+DIGI_BCN=1", "2");
        pass(5);
        assert(commandsRun.empty());
    }
    assert(config.rf.freq == 0 && fw::settings::flash.rf.freq == 0 && !timer.runs && ordered == 0);
    assert(off || update || fw::settings::flash.digi_delay == 700);
    pass(1); // Runs what has arrived meanwhile.
    sent.clear();
    offer("K1ABC", "AT!1", "3");
    pass(700);
    assert(commandsRun.size() == !off && !restarts && chips[0].freq == 0 && fw::settings::flash.rf.freq == 0);
    assert(std::count(sent.begin(), sent.end(), "K1ABC NOT CONFIRMED") == !off && (!off || sent.empty()));
}

// Every mode against signed, damaged, foreign and plain messages.
static void testModes()
{
    assert(uploadKey(smallKey) == Upload::Ok);
    // Into another character of the alphabet of the batches, so that it still looks like one.
    const auto damage = [](std::vector<std::string> parts) {
        char &last = parts.back().back();
        last = last == '!' ? '"' : last - 1;
        return parts;
    };
    unsigned number = 0;
    for (const CommandMode mode : {CommandMode::Off, CommandMode::Signed, CommandMode::Insecure})
    {
        assert(setMode(mode, true) == Switched::Ok);
        commandsRun.clear();
        sent.clear();
        const bool insecure = mode == CommandMode::Insecure;
        // Plain ones: with a number, without one, a command that is not allowed, and chat.
        assert(offer("K1ABC", "AT+DIGI_BCN=1", std::to_string(++number)) == (insecure ? Taken::Yes : Taken::Chat));
        pass(1);
        assert(offer("K1ABC", "AT+DIGI_BCN?^AT", "") == (insecure ? Taken::Yes : Taken::Chat));
        pass(1);
        assert(offer("K1ABC", "AT+HTTP_PASSWORD=x", std::to_string(++number)) == (insecure ? Taken::Yes : Taken::Chat));
        pass(1);
        assert(offer("K1ABC", "AT!1", std::to_string(++number)) == (insecure ? Taken::Yes : Taken::Chat));
        assert(offer("K1ABC", "ATTENTION please", std::to_string(++number)) == Taken::Chat);
        assert(offer("K1ABC", "Hello", "") == Taken::Chat);
        pass(20);
        assert(commandsRun == (insecure ? std::vector<std::string>{"AT+DIGI_BCN=1", "AT+DIGI_BCN?", "AT"} : std::vector<std::string>{}));
        assert(sent == (insecure ? std::vector<std::string>{"K1ABC 1/1 OK", "K1ABC 2/2 OK^OK", "K1ABC 0/1 NOT ALLOWED", "K1ABC NOT CONFIRMED"}
                                 : std::vector<std::string>{}));
        // A damaged batch and one of another station run in no mode.
        commandsRun.clear();
        sent.clear();
        assert(offerAll(damage(one.parts)) == (mode == CommandMode::Signed ? Taken::Yes : Taken::Chat)); // Used up in the last one.
        for (const std::string &part : one.parts)
            offer("K1ABC", part, "");
        pass(20);
        assert(commandsRun.empty());
        // A signed one runs once.
        sent.clear();
        offerAll(one.parts);
        pass(60);
        assert(commandsRun.size() == (mode == CommandMode::Signed) && info().next == (mode != CommandMode::Off));
    }
    // A space is in no batch, so with one it is chat.
    std::vector<std::string> spaced = messagesOf(trialPackets);
    spaced.back().back() = ' ';
    assert(uploadKey(lossKey) == Upload::Ok && offerAll(spaced) == Taken::Chat);
    // Insecure takes signed ones too. They keep their own confirmation.
    assert(uploadKey(lossKey) == Upload::Ok && offerAll(damage(messagesOf(trialPackets))) == Taken::Yes);
    pass(20);
    assert(commandsRun.empty() && info().trial.phase == Phase::Idle);
    // A trial of a stranger gives way to the one of the owner.
    assert(offer("K1ABC", "AT+RF_FREQ=433.775", "98") == Taken::Yes);
    pass(1);
    assert(info().trial.source == Source::Plain && info().trial.phase == Phase::Announced);
    commandsRun.clear();
    sent.clear();
    startTrial();
    assert(info().trial.source == Source::Signed && offer("N0CALL-7", "AT!1", "99") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 NOT CONFIRMED" && info().trial.phase == Phase::OnTrial);
    assert(offer("N0CALL-7", trialConfirm, "") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 #001 CONFIRMED" && fw::settings::flash.rf.freq == 433775);
}

static void testInsecure()
{
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok); // Without a key.
    // A value that the web pages refuse.
    fw::settings::memoryLeft = false;
    assert(offer("N0CALL-7", "AT+DIGI_DELAY=0^AT+SAVECONFIG", "5") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 NOT DONE, NO MEMORY" && commandsRun.empty());
    fw::settings::memoryLeft = true;
    assert(offer("N0CALL-7", "AT+DIGI_DELAY=0^AT+SAVECONFIG", "6") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 NOT DONE, digipeater delay out_of_range");
    assert(config.digi_delay == 600 && fw::settings::flash.digi_delay == 600 && !fw::settings::copied[0]);
    assert(console.lines.back() == "INSECURE command from N0CALL-7: all of them -> UNDONE");
    pass(4 * 60); // Two more messages may come.
    commandsRun.clear();
    sent.clear();
    // The same message from a digipeater, from APRS-IS and as a retry.
    for (const char *number : {"7", "7", "7", "8"})
    {
        assert(offer("N0CALL-7", "AT+DIGI_BCN=1", number) == Taken::Yes);
        pass(1);
    }
    assert(commandsRun.size() == 2 && sent.size() == 2);
    // A trial, and only the number that the device has told confirms it.
    commandsRun.clear();
    assert(offer("N0CALL-7", "AT+RF_FREQ=433.775", "9") == Taken::Yes);
    pass(10);
    assert(sent[2] == "N0CALL-7 TRIAL, CONFIRM WITH AT!1 WITHIN 10 MIN" && sent[3] == "N0CALL-7 CONFIRM WITH AT!1: 1/1 OK");
    assert(config.rf.freq == 433775 && fw::settings::flash.rf.freq == 0 && timer.runs);
    assert(offer("K1ABC", "AT!2", "1") == Taken::Yes);
    pass(1);
    assert(sent.back() == "K1ABC NOT CONFIRMED" && fw::settings::flash.rf.freq == 0);
    assert(offer("N0CALL-7", "AT!1", "10") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 CONFIRMED" && fw::settings::flash.rf.freq == 433775 && !timer.runs && !fw::settings::locked);
    // Over the limit: no ACK, no answer, and nothing runs.
    const size_t before = commandsRun.size();
    unsigned taken = 0;
    for (int i = 0; i < 20; ++i)
    {
        taken += offer("N0CALL-7", "AT", std::to_string(100 + i)) == Taken::Yes;
        pass(1);
    }
    assert(taken == commandsRun.size() - before && taken <= 1);
    // What still waits when the mode changes does not run.
    pass(600);
    assert(offer("N0CALL-7", "AT+DIGI_BCN=1", "200") == Taken::Yes && setMode(CommandMode::Signed) == Switched::Ok);
    pass(10);
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    pass(10);
    assert(commandsRun.size() == before + taken);
}

// As long as the mode is on, and in no other one.
static void testWarnings()
{
    const std::string warning = "WARNING: INSECURE, any station can change and restart this device by APRS message";
    assert(uploadKey(smallKey) == Upload::Ok);
    for (const CommandMode mode : {CommandMode::Off, CommandMode::Signed})
    {
        assert(setMode(mode) == Switched::Ok);
        offer("N0CALL-7", "AT+DIGI_BCN=1", "1");
        pass(1300);
        assert(console.lines.empty() && logLines.empty());
    }
    offerAll(one.parts);
    pass(20);
    assert(commandsRun.size() == 1 && console.lines.empty()); // A signed one needs no warning.
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    pass(1);
    assert(console.lines == std::vector<std::string>{warning});
    pass(598);
    assert(console.lines.size() == 1);
    pass(2);
    assert(console.lines.size() == 2);
    pass(24 * 3600);
    assert(console.lines.size() == 2 + 144);
    // Every command with its sender. Text from the air cannot control a terminal.
    console.lines.clear();
    assert(offer("N0CALL-7", "AT+TITLE=\xc2\x9b""2J^AT", "2") == Taken::Yes);
    pass(1);
    assert((console.lines == std::vector<std::string>{"INSECURE command from N0CALL-7: AT+TITLE=..2J -> OK", "INSECURE command from N0CALL-7: AT -> OK"}));
    // Another use has the port.
    consoleFree = false;
    assert(offer("N0CALL-7", "AT", "3") == Taken::Yes);
    pass(1);
    assert(logLines == std::vector<std::string>{"INSECURE command from N0CALL-7: AT -> OK"} && console.lines.size() == 2);
    // Nothing of it goes out on the air.
    for (const std::string &text : sent)
        assert(text.find("INSECURE") == std::string::npos);
    consoleFree = true;
    assert(setMode(CommandMode::Off) == Switched::Ok);
    pass(1300);
    assert(console.lines.size() == 2);
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    pass(1);
    assert(console.lines.size() == 3 && console.lines.back() == warning);
    // Off for a moment only: it warns again at once.
    assert(setMode(CommandMode::Off) == Switched::Ok);
    pass(5);
    assert(setMode(CommandMode::Insecure, true) == Switched::Ok);
    pass(1);
    assert(console.lines.size() == 4);
}

// Without this limit, each restart that a stranger causes would allow the next one.
static void testWaiting()
{
    assert(ordered <= 0); // Read once.
    for (const auto &[command, minutes] : {std::make_pair("AT+RESET", 60), std::make_pair("AT+RF_FREQ=433.775", 60), std::make_pair("AT+SAVECONFIG", 20)})
    {
        assert(offer("N0CALL-7", command, "1") == Taken::Yes);
        pass(1);
        assert(sent.back() == "N0CALL-7 NOT DONE, TRY AGAIN IN " + std::to_string(minutes) + " MIN");
    }
    assert(commandsRun.empty() && !fw::settings::locked && ordered <= 0);
    pass(60 * 60);
}

static void testRestart()
{
    mayRestart = true;
    // A mark that cannot be stored would be missing after the restart.
    flashWorks = false;
    for (const char *command : {"AT+RESET", "AT+RF_FREQ=433.775"})
    {
        assert(offer("N0CALL-7", command, "2") == Taken::Yes);
        pass(5);
        assert(sent.back() == "N0CALL-7 NOT DONE, FLASH FAILED" && !restarts && !fw::settings::locked && !timer.runs && !fw::updateRuns());
    }
    flashWorks = true;
    // It is there from the start of a trial until its confirmation, as the device could crash meanwhile.
    assert(offer("N0CALL-7", "AT+RF_FREQ=433.775", "3") == Taken::Yes);
    pass(1);
    assert(ordered == 1);
    pass(10);
    const std::string &told = sent.back();
    assert(offer("N0CALL-7", told.substr(told.find("AT!"), 4), "4") == Taken::Yes);
    pass(1);
    assert(sent.back() == "N0CALL-7 CONFIRMED" && ordered == 0);
    pass(600);
    assert(offer("N0CALL-7", "AT+SAVECONFIG^AT+RESET", "5") == Taken::Yes);
    pass(5);
    assert(sent.back() == "N0CALL-7 2/2 OK^RESTART" && restarts && ordered == 1);
}

// Everything starts anew with the device, so each start has a process of its own.
static void testRestarted()
{
    struct Start { esp_reset_reason_t reason; int ordered; bool waits; };
    for (const Start &start : {Start{ESP_RST_POWERON, -1, false}, {ESP_RST_POWERON, 1, false}, {ESP_RST_EXT, 1, false},
                               {ESP_RST_SW, -1, false}, {ESP_RST_SW, 0, false}, {ESP_RST_SW, 1, true}, // From the web page or after an update: no mark.
                               {ESP_RST_BROWNOUT, 0, true}, {ESP_RST_BROWNOUT, 1, true}, {ESP_RST_PANIC, 0, true},
                               {ESP_RST_TASK_WDT, 0, true}, {ESP_RST_DEEPSLEEP, 0, true},
                               {ESP_RST_POWERON, unreadable, true}, {ESP_RST_EXT, unreadable, true}, {ESP_RST_SW, unreadable, true}})
    {
        fflush(stdout);
        const pid_t child = fork();
        if (!child)
        {
            resetReason = start.reason;
            ordered = start.ordered;
            assert(info().store == (ordered == unreadable ? Info::Store::Failed : Info::Store::Empty) && setMode(CommandMode::Insecure, true) == Switched::Ok);
            pass(1);
            if (start.waits)
                testWaiting();
            testRestart();
            _exit(0);
        }
        int status = 0;
        assert(waitpid(child, &status, 0) == child && status == 0);
    }
    // The owner orders a restart with a signature. Strangers get no wait for that, and no mark is needed.
    assert(uploadKey(lossKey) == Upload::Ok && setMode(CommandMode::Signed) == Switched::Ok);
    mayRestart = true;
    startTrial();
    pass(620);
    assert(restarts && ordered == -1);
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
    else if (argc > 1 && !strcmp(argv[1], "modes"))
        testModes();
    else if (argc > 1 && !strcmp(argv[1], "insecure"))
        testInsecure();
    else if (argc > 1 && !strcmp(argv[1], "restarted"))
        testRestarted();
    else if (argc > 1 && !strcmp(argv[1], "warnings"))
        testWarnings();
    else if (argc > 1 && (!strcmp(argv[1], "off") || !strcmp(argv[1], "save") || !strcmp(argv[1], "update-first")))
        testOwner(strcmp(argv[1], "update-first") ? argv[1] : "update");
    else if (argc > 1 && !strcmp(argv[1], "radio"))
        testRadio();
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
