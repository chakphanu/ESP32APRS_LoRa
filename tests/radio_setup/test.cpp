// Every writer of the radio settings reaches the chip through taskAPRSPoll, and no
// frame leaves with settings that the chip does not have.
#include "main.h"
#include "LibAPRSesp.h"
#include "radio_hooks.h"
#include "app/power_activity.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "commands/setting_commands.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include "../../src/radio/chip_settings.h"
#include <cassert>
#include <tuple>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <new>
#include <string>
#include <thread>
#include <utility>

using namespace fw::radio;

Configuration config;
statusType status;
std::atomic<bool> ax25_stateTx{false};
#ifdef RF2
static bool rf2Busy = false;
static unsigned freeAnswers = UINT32_MAX; // then a frame has come
#endif
static std::function<void()> duringInit;
static std::atomic<uint32_t> tick{UINT32_MAX - 2000}; // the clock turns over on the way
unsigned long millis() { return tick; }
void fw::power::noteActivity() {}

bool saveConfiguration(const char *, const Configuration &) { return true; }
static float freqInFile = 0;
LoadResult loadConfiguration(const char *, Configuration &loaded)
{
    loaded.rf.freq = freqInFile;
    return {true};
}

// Low heap: nothing as large as the settings can be allocated.
static std::atomic<bool> lowHeap{false};
void *operator new(size_t size, const std::nothrow_t &) noexcept
{
    return lowHeap && size >= sizeof(Configuration) ? nullptr : std::malloc(size);
}
void *operator new(size_t size)
{
    void *const memory = operator new(size, std::nothrow);
    if (!memory)
        throw std::bad_alloc();
    return memory;
}
void operator delete(void *memory) noexcept { std::free(memory); }
void operator delete(void *memory, size_t) noexcept { std::free(memory); }
void operator delete(void *memory, const std::nothrow_t &) noexcept { std::free(memory); }

static unsigned setups[2] = {};
using fw::radio::RadioSettings;
static RadioSettings polled; // what the poll works with; a setup refreshes it, too
static struct { RadioSettings rf, rf1; } chip; // what each chip was set up with

static bool same(const RadioSettings &a, const RadioSettings &b)
{
    const auto values = [](const RadioSettings &s) {
        return std::make_tuple(s.enabled, s.type, s.mode, s.ax25, s.truncate, s.cad, s.dio1, s.lnaExtDb, s.rxBoost, s.bandwidthKhz,
                               s.sclk, s.miso, s.mosi, s.nss, s.dio0, s.reset, s.rxEn, s.txEn, s.freq, s.freqOffset,
                               s.br, s.sf, s.cr, s.sync, s.power, s.preamble, s.shaping, s.encoding);
    };
    return values(a) == values(b);
}
// Written out here: chipSettings() is what is under test. Both radios share the SPI pins of rf.
static bool isStored(const RadioSettings &settings, uint8_t channel)
{
    const RadioConfig &r = channel == 1 ? config.rf : config.rf1;
    const bool ax25 = r.ax25 || r.mode == RF_MODE_GFSK || r.mode == RF_MODE_G3RUH;
    return same(settings, {r.en, r.type, r.mode, ax25, r.truncate, r.cad, r.dio1_gpio, static_cast<float>(r.lna_ext), r.rx_boost,
                           r.bw, config.rf.sclk_gpio, config.rf.miso_gpio, config.rf.mosi_gpio, r.nss_gpio, r.dio0_gpio,
                           r.reset_gpio, r.rx_gpio, r.tx_gpio, r.freq, r.freq_offset, r.br, r.sf, r.cr, r.sync, r.power,
                           r.preamble, r.shaping, r.encoding});
}
static bool ready(uint8_t channel) { return static_cast<bool>(SameSettings(channel)); }
// APRS over FSK is AX.25, whatever the stored flag says. LoRa keeps the choice.
static void testFskIsAx25()
{
    const Configuration before = config;
    const struct { uint8_t mode; bool always; } modes[] = {{RF_MODE_LoRa, false}, {RF_MODE_G3RUH, true}, {RF_MODE_GFSK, true}};
    for (const auto &m : modes)
        for (const bool stored : {false, true})
        {
            config.rf.mode = m.mode;
            config.rf.ax25 = stored;
            assert(fw::radio::chipSettings(config, 1).ax25 == (stored || m.always));
        }
    config.rf.mode = before.rf.mode;
    config.rf.ax25 = before.rf.ax25;
}
bool APRS_init(uint8_t channel, const RadioSettings &settings)
{
    assert(setupPending(channel) && !ready(channel));
    ++setups[channel - 1];
    if (duringInit)
        std::exchange(duringInit, nullptr)();
    if (channel == 1)
        polled = chip.rf = settings;
    else
        chip.rf1 = settings;
    return false;
}
static bool failed = false; // RF1
bool APRS_txUnderWay(uint8_t channel)
{
#ifdef RF2
    if (channel == 2)
        return rf2Busy || !freeAnswers || !freeAnswers--;
#endif
    assert(channel == 1);
    return ax25_stateTx && !failed;
}

static uint32_t seen = UINT32_MAX;
bool APRS_poll()
{
    radioReadSettings(&seen, [](const RadioSettings *settings) { polled = settings[0]; });
    assert(same(polled, chip.rf));
    return false;
}

struct Stop {};
static uint32_t endAt;
void vTaskDelay(TickType_t ticks)
{
    if (int32_t(tick - endAt) >= 0)
        throw Stop{};
    tick += ticks;
}
static void run(uint32_t ms)
{
    endAt = tick + ms;
    try { taskAPRSPoll(nullptr); } catch (const Stop &) {}
}

static bool chipHasAll()
{
    bool all = isStored(chip.rf, 1);
#ifdef RF2
    all = all && isStored(chip.rf1, 2);
#endif
    return all;
}
static void settle()
{
    run(2000);
    assert(chipHasAll() && !setupPending(1) && ready(1));
    setups[0] = setups[1] = 0;
}

static std::string at(const char *command)
{
    fw::settings::Edit edit;
    assert(edit);
    const auto reply = fw::at::settingCommand(fw::at::parse(command), config, AtSource::Serial);
    assert(reply);
    return *reply;
}
static void power(int8_t value)
{
    fw::settings::Edit edit;
    config.rf.power = value;
}

// Serial, Bluetooth, MQTT and messages share one AT handler.
static void testAt()
{
    // Four commands with 50 ms between them are one setup.
    for (const char *command : {"AT+RF_MODE=2", "AT+RF_BW=12.5", "AT+RF_BR=9.6", "AT+RF_AX25=1"})
    {
        assert(at(command) == "OK" && setupPending(1) && !ready(1));
        run(50);
        assert(!setups[0] && setupPending(1) && !ready(1) && polled.mode != 2);
    }
    run(400);
    assert(setups[0] == 1 && chip.rf.mode == 2 && chip.rf.ax25 && polled.mode == 2 && ready(1));
    settle();

    // A query is an edit as well, but changes nothing.
    assert(at("AT+RF_MODE?") == "2" && setupPending(1) && ready(1));
    run(20);
    assert(!setupPending(1) && !setups[0]);

    // Changed and changed back.
    at("AT+RF_POWER=3");
    run(50);
    at(("AT+RF_POWER=" + std::to_string(chip.rf.power)).c_str());
    assert(setupPending(1));
    run(400);
    assert(!setups[0] && !setupPending(1) && ready(1));

    // A mode whose other settings are still missing: the chip keeps the old ones and no
    // frame goes out, until they fit.
    const RadioSettings fsk = chip.rf;
    const RadioConfig storedFsk = config.rf;
    assert(at("AT+RF_MODE=1") == "OK");
    run(5000);
    assert(!setups[0] && setupPending(1) && setupHeld(1) && !ready(1) && same(chip.rf, fsk));
    assert(unfitSetting(1) == std::string("bandwidth"));
    // Back to the old mode.
    assert(at("AT+RF_MODE=2") == "OK");
    run(400);
    assert(!setups[0] && !setupHeld(1) && !setupPending(1) && ready(1) && !unfitSetting(1));
    assert(at("AT+RF_MODE=1") == "OK");
    run(400);
    assert(!setups[0] && setupHeld(1));
    assert(at("AT+RF_BW=500") == "OK");
    run(400);
    assert(setups[0] == 1 && chip.rf.mode == 1 && chip.rf.bandwidthKhz == 500 && ready(1) && !setupHeld(1) && !unfitSetting(1));
    settle();
    // A radio that is off needs nothing, and comes on only with settings that fit.
    at("AT+RF_MODE=2");
    at("AT+RF_EN=0");
    run(400);
    assert(setups[0] == 1 && !chip.rf.enabled && !setupPending(1) && !unfitSetting(1));
    at("AT+RF_EN=1");
    run(2000);
    assert(setups[0] == 1 && setupPending(1) && !ready(1));
    at(("AT+RF_BW=" + std::to_string(fsk.bandwidthKhz)).c_str());
    settle();
    // What the chip already had goes on: old firmware took more.
    {
        fw::settings::Edit edit;
        config.rf.bw = 11;
    }
    // The owner is told, but the radio sends: at the start, and after another change.
    startRadios();
    assert(chip.rf.bandwidthKhz == 11 && unfitSetting(1) == std::string("bandwidth") && !setupHeld(1));
    run(2000);
    assert(ready(1) && !setupPending(1));
    power(fsk.power + 1);
    run(2000);
    assert(chip.rf.bandwidthKhz == 11 && chip.rf.power == fsk.power + 1 && ready(1));
    assert(unfitSetting(1) == std::string("bandwidth") && !setupHeld(1));
    // Also after it was off for a while, and after changes in the meantime.
    for (const bool changed : {false, true})
    {
        at("AT+RF_EN=0");
        run(2000);
        assert(!chip.rf.enabled && !setupHeld(1) && !unfitSetting(1));
        if (changed)
            power(fsk.power);
        run(2000);
        at("AT+RF_EN=1");
        run(2000);
        assert(chip.rf.enabled && chip.rf.bandwidthKhz == 11 && ready(1) && !setupHeld(1) && unfitSetting(1) == std::string("bandwidth"));
    }
    // One more that does not fit is what the radio waits for, so that one is named.
    {
        fw::settings::Edit edit;
        config.rf.power = 25;
        config.rf.cr = 12;
    }
    run(2000);
    assert(setupHeld(1) && unfitSetting(1) == std::string("power"));
    {
        fw::settings::Edit edit;
        config.rf = storedFsk;
    }
    settle();

    // A writer that does not stop delays the setup for a second, and no frame gets out.
    for (int i = 0; i < 25; ++i)
    {
        power(i % 2 ? 5 : 6);
        run(100);
        assert(!ready(1) && setups[0] <= 2 && setupPending(1));
        assert(i < 11 || setups[0]);
    }
    settle();
}

// These write all values under one lock: the API, the old pages, Factory, LoadCFG.
static void testOthers()
{
    const auto expectOne = [](float freq) {
        assert(setupPending(1) && !ready(1) && polled.freq != freq);
        run(400);
        assert(setups[0] == 1 && chip.rf.freq == freq && polled.freq == freq && !setupPending(1));
        settle();
    };
    {
        fw::settings::Edit edit; // as store() of the API does
        RadioConfig draft = config.rf;
        draft.freq = 434.5F;
        config.rf = draft;
        assert(edit.save());
    }
    expectOne(434.5F);
    {
        fw::settings::Edit edit; // as /mod does: pins, too
        config.rf.nss_gpio = 21;
        config.rf.freq = 435;
    }
    expectOne(435);
    assert(chip.rf.nss == 21);
    {
        fw::settings::Edit edit;
        defaultConfig(config);
    }
    expectOne(config.rf.freq);
    assert(chip.rf.nss == 18);
    freqInFile = 436;
    assert(fw::settings::reload() == fw::settings::ReloadResult::Loaded);
    expectOne(436);
    // Other settings do not touch the chip or hold a frame back.
    {
        fw::settings::Edit edit;
        config.igate_en = !config.igate_en;
    }
    assert(ready(1));
    run(400);
    assert(!setups[0]);
}

// A frame that the radio has leaves first, with the settings it was queued for.
static void testFrames()
{
    ax25_stateTx = true;
    power(3);
    run(3000);
    assert(!setups[0] && setupPending(1) && polled.power != 3 && !ready(1));
    ax25_stateTx = false;
    run(10);
    assert(setups[0] == 1 && polled.power == 3 && ready(1));
    settle();

    // One that waits for a failed radio must not keep the settings from it, which may
    // be what it needs.
    ax25_stateTx = failed = true;
    power(5);
    run(320);
    assert(setups[0] == 1 && polled.power == 5);
    ax25_stateTx = failed = false;
    settle();

    // The handoff keeps the settings and the chip as they are.
    {
        power(4);
        run(280);
        settle();
        const SameSettings same(1);
        assert(same);
        run(2000);
        std::thread([] { assert(!fw::settings::Read{}); }).join();
        assert(!setups[0]);
    }

    // A change during a setup, which can be long, gets one more.
    power(7);
    duringInit = [] {
        tick += 20000;
        power(8);
    };
    run(320);
    assert(setups[0] == 1 && chip.rf.power == 7 && setupPending(1) && !ready(1) && polled.power == 7);
    run(400);
    assert(setups[0] == 2 && polled.power == 8 && ready(1));
    settle();
}

// The transmit queue waits for the setup, so it must not need memory that may be gone.
static void testLowHeap()
{
    lowHeap = true;
    power(5);
    run(400);
    assert(setups[0] == 1 && chip.rf.power == 5 && ready(1));
    lowHeap = false;
    settle();
}

#ifdef RF2
static void testSecond()
{
    rf2Busy = true;
    assert(at("AT+RF1_POWER=5") == "OK");
    run(50);
    assert(setupPending(2) && !ready(2) && !setupPending(1) && ready(1));
    power(6);
    run(500);
    assert(setups[0] == 1 && !setups[1] && !setupPending(1) && setupPending(2)); // does not wait for it
    rf2Busy = false;
    run(20);
    assert(setups[1] == 1 && chip.rf1.power == 5 && !setupPending(2) && ready(2));
    settle();

    // A frame that is queued just before the setup takes the lock still goes first.
    at("AT+RF1_POWER=9");
    run(200);
    freeAnswers = 1;
    run(500);
    assert(!freeAnswers && !setups[1] && setupPending(2));
    freeAnswers = UINT32_MAX;
    run(20);
    assert(setups[1] == 1 && chip.rf1.power == 9);
    settle();
}
#endif

int main()
{
    assert(fw::settings::initialize());
    defaultConfig(config);
    config.rf.power = 2;
    // Boot. Before it nothing is known of the chip, and the poll waits.
    assert(setupPending(1) && !ready(1));
    run(50);
    assert(!setups[0]);
    startRadios();
    assert(setups[0] == 1 && chipHasAll() && !setupPending(1) && ready(1) && !unfitSetting(1));
    AFSKInitAct = true;
    run(1000);
    assert(setups[0] == 1 && polled.power == 2);
    settle();

    testFskIsAx25();
    testAt();
    testOthers();
    testFrames();
    testLowHeap();
#ifdef RF2
    testSecond();
#endif
    assert(tick < 1000000); // turned over
    std::cout << "Radio settings reach the chip\n";
}
