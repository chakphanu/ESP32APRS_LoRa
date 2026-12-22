// New radio settings reach the chip in taskAPRSPoll, and the poll sees them only
// after that.
#include "main.h"
#include "LibAPRSesp.h"
#include "RadioHooks.h"
#include "app/power_activity.h"
#include "app/statistics.h"
#include "board/power_state.h"
#include "config_persistence.h"
#include "radio/setup.h"
#include <cassert>
#include <functional>
#include <iostream>
#include <string>
#include <utility>

using namespace fw::radio;

Configuration config;
statusType status;
bool AFSKInitAct = true;
std::atomic<bool> ax25_stateTx{false};
static bool rf2Busy = false;
static std::string log;
static std::function<void()> duringInit;
void fw::power::noteActivity() {}

bool saveConfiguration(const char *, const Configuration &) { return true; }
bool loadConfiguration(const char *, Configuration &) { return true; }

static int8_t copied = 0; // what the poll works with
static bool init(uint8_t channel, int8_t power)
{
    log += "init" + std::to_string(channel) + ":" + std::to_string(power) + " ";
    assert(setupPending(channel) && !setupWaiting(channel));
    if (duringInit)
        std::exchange(duringInit, nullptr)();
    return false;
}
bool APRS_init(Configuration *cfg) { return init(1, cfg->rf.power); }
#ifdef RF2
bool APRS_init2(Configuration *cfg) { return init(2, cfg->rf1.power); }
#endif
bool APRS_rf2TxBusy() { return rf2Busy; }
bool APRS_poll()
{
    static uint32_t seen = UINT32_MAX;
    radioReadSettings(&seen, [](const Config_Struct &settings) { copied = settings.rf.power; });
    log += "poll:" + std::to_string(copied) + " ";
    return false;
}

struct Stop {};
static int passes;
void vTaskDelay(TickType_t) { if (!passes--) throw Stop{}; }
static std::string run(int count = 1)
{
    log.clear();
    passes = count;
    try { taskAPRSPoll(nullptr); } catch (const Stop &) {}
    return log;
}
static void edit(uint8_t channel, int8_t power)
{
    fw::settings::Edit edit;
    assert(edit);
#ifdef RF2
    if (channel == 2)
        config.rf1.power = power;
#endif
    if (channel == 1)
        config.rf.power = power;
    requestSetup(channel);
}

int main()
{
    assert(fw::settings::initialize());
    config.rf.power = 1;
    assert(run(2) == "poll:1 poll:1 " && !setupPending(1));
    edit(1, 2);
    assert(setupPending(1) && !setupPending(2));
    assert(run(2) == "init1:2 poll:2 poll:2 " && !setupPending(1));

    // A queued frame goes out first, with the old settings.
    ax25_stateTx = true;
    edit(1, 3);
    edit(1, 4); // one setup for both
    assert(run(2) == "poll:2 poll:2 " && setupPending(1));
    ax25_stateTx = false;
    assert(run(2) == "init1:4 poll:4 poll:4 " && !setupPending(1));

    // The same for the second radio. The first does not wait for it.
#ifdef RF2
    rf2Busy = true;
    edit(2, 5);
    edit(1, 6);
    assert(run() == "init1:6 poll:4 " && setupPending(2) && !setupPending(1));
    rf2Busy = false;
    assert(run() == "init2:5 poll:6 " && !setupPending(2));
#endif

    // A request during a setup, which can be long, asks for another one.
    edit(1, 7);
    duringInit = [] { edit(1, 8); };
    assert(run() == "init1:7 poll:" + std::to_string(copied) + " " && setupPending(1) && copied != 8);
    assert(run() == "init1:8 poll:8 " && !setupPending(1));

    // Nothing runs while the radios are not started, and nothing is lost.
    AFSKInitAct = false;
    edit(1, 9);
    assert(run(2).empty() && setupPending(1));
    AFSKInitAct = true;
    assert(run() == "init1:9 poll:9 ");
    std::cout << "Radio setup requests passed\n";
}
