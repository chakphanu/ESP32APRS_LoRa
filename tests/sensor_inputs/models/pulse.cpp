#include "worker.h"
#include "board/digital_input.h"
#include "config_persistence.h"
#include "config/standby_delay.h"
#include "sensors/lifecycle.h"
#include "../../../src/sensors/pulse.h"
#include <cmath>
#include "sensor.h"
#include <algorithm>
#include <cstring>
#include <cstdio>

extern Configuration config, reloadConfig;
extern void (*interrupts[64])();

namespace sensor_test {
namespace {

int pinEvents(const char *kind, int pin)
{
    return std::count_if(events.begin(), events.end(), [&](const Event &event) {
        return std::strcmp(event.kind, kind) == 0 && event.bus == pin;
    });
}

bool reload()
{
    return fw::settings::reload() == fw::settings::ReloadResult::Loaded;
}

// A rate for these pulses and a whole number of milliseconds. tests/sensor_pulse has the times.
bool isRate(double sample, double pulses)
{
    const double elapsedMs = pulses * 1000 / sample;
    return pulses ? elapsedMs >= 1000 && elapsedMs <= now_ms && std::fabs(elapsedMs - std::round(elapsedMs)) < 1e-6 : sample == 0;
}

// The next read has these pulses.
bool sampled(int row, float pulses)
{
    const bool rain = config.sensor[row].type == SENSOR_RAIN;
    const unsigned channel = config.sensor[row].port - PORT_CNT_0;
    if (!rain) now_ms += 1000;
    initialize(false);
    const bool success = (rain || fw::sensor::pendingPulses(channel) == pulses) && sampleRow(row);
    const double sample = sen[row].sample;
    if (!success || !sen[row].visable || !(rain ? sample == pulses : isRate(sample, pulses)) || fw::sensor::pendingPulses(channel)) {
        std::printf("row %d read=%d visible=%d sample=%g expected=%g\n",
                    row, success, sen[row].visable, sample, pulses);
        return false;
    }
    return true;
}

bool unavailable(int row)
{
    const bool success = sampleRow(row);
    if (success || sen[row].visable || sen[row].timeTick != millis() + 30000) {
        std::printf("row %d read=%d visible=%d retry=%lu expected=%lu\n",
                    row, success, sen[row].visable, sen[row].timeTick, millis() + 30000);
        return false;
    }
    return true;
}

bool reconfigure()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    initialize(true);
    config.sensor[0].address = 9;
    initialize(true);
    return pinEvents("attachInterrupt", 8) == 1 &&
        pinEvents("detachInterrupt", 8) == 1 &&
        pinEvents("attachInterrupt", 9) == 1 &&
        !interrupts[8] && interrupts[9];
}

bool movePin(bool post, bool pending)
{
    setupRow(0, PORT_CNT_0, 8, 1);
    initialize(false);
    bool ok = interrupts[8] && sampled(0, 0);
    if (pending) pulsePin(8, 3);
    if (post) {
        fw::settings::Edit edit;
        if (!edit) return false;
        config.sensor[0].address = 9;
        fw::sensor::requestReset();
        ok &= edit.save();
    } else {
        reloadConfig = config;
        reloadConfig.sensor[0].address = 9;
        ok &= reload();
    }
    initialize(false);
    ok &= !interrupts[8] && interrupts[9] &&
        pinEvents("detachInterrupt", 8) == 1 && pinEvents("attachInterrupt", 9) == 1;
    if (!pending) pulsePin(8, 5);
    pulsePin(9, 2);
    return sampled(0, 2) && ok;
}

bool enableInReady()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    config.sensor[0].enable = false;
    setupRow(1, PORT_CNT_1, 9, 60);
    initialize(false);
    pulsePin(9, 4);
    bool ok = !interrupts[8] && sampled(1, 4);
    const auto other = sen[1];
    reloadConfig = config;
    reloadConfig.sensor[0].enable = true;
    ok &= reload();
    initialize(false);
    ok &= interrupts[8] && pinEvents("attachInterrupt", 8) == 1;
    pulsePin(8, 3);
    return sampled(0, 3) && sameRuntime(other, sen[1]) && ok;
}

bool interruptedInit()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_ADS1115_I2C0, 1, 1);
    bool ok = true;
    io_hook = [](const char *point, int arg) {
        if (std::strcmp(point, "ads.begin") || arg != 0) return;
        reloadConfig = config;
        reloadConfig.sensor[0].address = 10;
        if (!reload()) throw StopTask{};
        io_hook = nullptr;
    };
    delay_hook = [] {
        if (millis() == 1500) {
            pulsePin(10, 2);
        }
    };
    ok &= workerFor(11800);
    std::printf("init row visible=%d sample=%g\n", sen[0].visable, sen[0].sample);
    return ok && !io_hook && !ioUnderSettings &&
        pinEvents("attachInterrupt", 8) == 1 &&
        pinEvents("detachInterrupt", 8) == 1 &&
        !interrupts[8] && interrupts[10] && sen[0].visable && isRate(sen[0].sample, 2);
}

bool reenable(bool invalid)
{
    setupRow(0, PORT_CNT_0, 8, 1);
    initialize(false);
    bool ok = sampled(0, 0);
    pulsePin(8, 3);
    reloadConfig = config;
    if (invalid)
        reloadConfig.sensor[0].address = 264;
    else
        reloadConfig.sensor[0].enable = false;
    ok &= reload();
    initialize(false);
    ok &= !interrupts[8];
    pulsePin(8, 5);
    if (invalid) ok &= unavailable(0);
    else ok &= !sen[0].visable;
    reloadConfig.sensor[0].enable = true;
    reloadConfig.sensor[0].address = 8;
    ok &= reload();
    initialize(false);
    ok &= interrupts[8] != nullptr;
    pulsePin(8, 2);
    return sampled(0, 2) && ok;
}

bool calibration()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    config.sensor[0].type = SENSOR_RAIN;
    config.sensor[0].eqns[1] = 2;
    initialize(false);
    pulsePin(8, 3);
    bool ok = sampled(0, 6);
    pulsePin(8, 2);
    reloadConfig = config;
    reloadConfig.sensor[0].eqns[1] = 3;
    ok &= reload();
    initialize(false);
    return sampled(0, 12) && ok && pinEvents("attachInterrupt", 8) == 1 &&
        pinEvents("detachInterrupt", 8) == 0;
}

bool swapPins()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_1, 9, 1);
    initialize(false);
    pulsePin(8, 5);
    pulsePin(9, 6);
    reloadConfig = config;
    reloadConfig.sensor[0].address = 9;
    reloadConfig.sensor[1].address = 8;
    bool ok = reload();
    initialize(false);
    pulsePin(9, 2);
    pulsePin(8, 3);
    ok &= sampled(0, 2);
    ok &= sampled(1, 3);
    return ok && interrupts[8] && interrupts[9];
}

bool firstReceiver()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    config.sensor[0].enable = false;
    setupRow(1, PORT_CNT_0, 8, 2);
    setupRow(2, PORT_CNT_0, 9, 3);
    initialize(false);
    pulsePin(8, 2);
    pulsePin(9, 3);
    bool ok = sampleRow(2) && sen[1].visable && isRate(sen[1].sample, 5) &&
        !sen[0].visable && !sen[2].visable;
    pulsePin(9, 4);
    return sampled(1, 4) && ok && !sen[2].visable;
}

bool deduplicate()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_0, 8, 1);
    initialize(false);
    bool ok = pinEvents("attachInterrupt", 8) == 1;
    pulsePin(8, 3);
    reloadConfig = config;
    reloadConfig.sensor[0].enable = false;
    ok &= reload();
    initialize(false);
    ok &= interrupts[8] && pinEvents("detachInterrupt", 8) == 0 && sampled(1, 3);
    reloadConfig.sensor[1].enable = false;
    ok &= reload();
    initialize(false);
    return ok && !interrupts[8] && pinEvents("detachInterrupt", 8) == 1;
}

bool conflict()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_1, 8, 1);
    setupRow(2, PORT_CNT_1, 9, 1);
    initialize(false);
    bool ok = !interrupts[8];
    pulsePin(9, 3);
    ok &= unavailable(0);
    ok &= unavailable(1);
    ok &= !sen[2].visable;
    reloadConfig = config;
    reloadConfig.sensor[0].address = 10;
    ok &= reload();
    initialize(false);
    pulsePin(10, 2);
    pulsePin(8, 3);
    pulsePin(9, 4);
    ok &= sampled(0, 2);
    ok &= sampled(1, 7);
    return ok && !sen[2].visable;
}

bool conflictInReady()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_1, 9, 1);
    initialize(false);
    pulsePin(8, 2);
    pulsePin(9, 3);
    bool ok = sampled(0, 2);
    ok &= sampled(1, 3);
    reloadConfig = config;
    reloadConfig.sensor[0].address = 9;
    ok &= reload();
    initialize(false);
    ok &= !interrupts[8] && !interrupts[9];
    ok &= unavailable(0);
    ok &= unavailable(1);
    reloadConfig.sensor[0].address = 8;
    ok &= reload();
    initialize(false);
    pulsePin(8, 4);
    pulsePin(9, 5);
    ok &= sampled(0, 4);
    ok &= sampled(1, 5);
    return ok;
}

bool invalidWidth()
{
    setupRow(0, PORT_CNT_0, 264, 1);
    setupRow(1, PORT_CNT_0, 9, 1);
    setupRow(2, PORT_CNT_1, 10, 1);
    initialize(false);
    bool ok = !interrupts[8] && !interrupts[9];
    pulsePin(9, 3);
    ok &= unavailable(0);
    ok &= unavailable(1);
    pulsePin(10, 4);
    ok &= sampled(2, 4);
    reloadConfig = config;
    reloadConfig.sensor[0].address = 65535;
    ok &= reload();
    initialize(false);
    ok &= unavailable(0) && !interrupts[9];
    reloadConfig.sensor[0].address = 8;
    ok &= reload();
    initialize(false);
    pulsePin(8, 2);
    pulsePin(9, 3);
    return sampled(0, 5) && ok && !sen[1].visable;
}

bool preserveOtherChannel()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_1, 10, 1);
    initialize(false);
    pulsePin(10, 3);
    bool ok = sampled(1, 3);
    auto other = sen[1];
    pulsePin(8, 3);
    pulsePin(10, 4);
    reloadConfig = config;
    reloadConfig.sensor[0].address = 9;
    ok &= reload();
    initialize(false);
    ok &= sameRuntime(other, sen[1]);
    pulsePin(9, 2);
    ok &= sampled(0, 2);
    ok &= sampled(1, 4);
    return ok && pinEvents("attachInterrupt", 10) == 1 &&
        pinEvents("detachInterrupt", 10) == 0;
}

bool sharedRetry(bool first)
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_0, 9, 1);
    fw::board::fake::failAttach = first ? 8 : 9;
    static bool detached;
    delay_hook = [] {
        if (millis() == 1500) {
            detached = !interrupts[8] && !interrupts[9];
            pulsePin(8, 3);
            pulsePin(9, 5);
            fw::board::fake::failAttach = -1;
        }
    };
    if (!workerFor(11800) || !detached || !interrupts[8] || !interrupts[9] ||
        sen[0].visable || sen[1].visable || sen[0].timeTick != 41200 ||
        sen[1].timeTick != 41200) return false;
    pulsePin(8, 1);
    pulsePin(9, 2);
    return sampled(0, 3);
}

bool retryAtWrap()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_0, 9, 1);
    fw::board::fake::failAttach = 8;
    delay_hook = [] {
        if (millis() == 11200) {
            fw::board::fake::failAttach = -1;
            now_ms = UINT32_MAX - 500;
            stop_ms = UINT32_MAX - 400;
            // The jump stands for a run of 49 days: the rows are due just before it.
            for (auto &row : sen)
                row.timeTick = UINT32_MAX - 501;
        }
    };
    return workerFor(11800) && !sen[0].visable && !sen[1].visable &&
        sen[0].timeTick == 29499 && sen[1].timeTick == 29499;
}

bool aggregateChange()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    config.sensor[0].type = SENSOR_RAIN;
    config.sensor[0].averagerate = 1;
    initialize(false);
    pulsePin(8, 4);
    if (!sampled(0, 4) || sen[0].average != 4) return false;
    pulsePin(8, 6);
    setupRow(1, PORT_CNT_0, 9, 1);
    initialize(false);
    // Published rainfall stays with the unchanged row. Discard only
    // unattributable raw pulses from the former set of physical inputs.
    if (sen[0].visable || sen[0].sample != 4 || sen[0].average != 4) return false;
    pulsePin(8, 2);
    pulsePin(9, 3);
    return sampled(0, 9) && sen[0].average == 9;
}

bool deferredRelease()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_1, 10, 1);
    initialize(true);
    pulsePin(8, 3);
    pulsePin(10, 6);
    fw::board::fake::failRelease = 8;
    config.sensor[0].address = 9;
    initialize(false);
    bool ok = interrupts[8] && !interrupts[9] && unavailable(0) && sampled(1, 6);
    pulsePin(8, 5);
    fw::board::fake::failRelease = -1;
    initialize(false);
    pulsePin(9, 2);
    return ok && !interrupts[8] && interrupts[9] && sampled(0, 2) &&
           pinEvents("detachInterrupt", 8) == 1;
}

bool failedAttachment()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    setupRow(1, PORT_CNT_0, 9, 1);
    fw::board::fake::failAttach = 9;
    initialize(true);
    if (interrupts[8] || interrupts[9] || !unavailable(0)) return false;
    fw::board::fake::failAttach = -1;
    if (!unavailable(0) || !interrupts[8] || !interrupts[9]) return false;
    pulsePin(8, 1);
    pulsePin(9, 2);
    return sampled(0, 3);
}

bool rainAfterRebind()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    config.sensor[0].type = SENSOR_RAIN;
    initialize(false);
    pulsePin(8, 3);

    // Lose the pin claim, then restore it so the old callback can be stopped.
    const auto callback = interrupts[8];
    interrupts[8] = nullptr;
    if (!unavailable(0))
        return false;
    interrupts[8] = callback;

    // A failed reattach must keep the same rollback point for the next try.
    fw::board::fake::failAttach = 8;
    if (!unavailable(0) || fw::sensor::pendingPulses(0) != 3)
        return false;
    fw::board::fake::failAttach = -1;
    if (!unavailable(0) || !interrupts[8])
        return false;

    pulsePin(8, 2);
    return sampled(0, 5) && sampleRow(0) && sen[0].sample == 5;
}

bool deferredAdc()
{
    setupRow(0, PORT_CNT_0, 8, 1);
    initialize(true);
    pulsePin(8, 3);
    config.sensor[0].address = 9;
    bool released = false;
    static bool retired;
    fw::board::adcInputsHook = [](uint64_t, uint64_t) {
        retired = !interrupts[8] && !interrupts[9];
        return false;
    };
    if (sampleRow(0)) return false;
    released = retired && !interrupts[8] && !interrupts[9];
    fw::board::adcInputsHook = nullptr;
    initialize(false);
    pulsePin(9, 4);
    return released && interrupts[9] && sampled(0, 4);
}

// The pins count while no worker runs, as over a deep sleep, or while it is parked for a
// light sleep. Nobody knows for how long, so a rate begins with the wake and the rain does not.
bool sleepAndWake(bool deep, bool rain)
{
    static unsigned long awake;
    static bool parked, more;
    awake = 0;
    parked = more = false;
    fw::settings::publishStandbyDelay(60); // As at boot. It bounds the time of the first rate.
    setupRow(0, PORT_CNT_0, 8, 60);
    if (rain) config.sensor[0].type = SENSOR_RAIN;
    delay_hook = [] {
        if (millis() == 11300) pulsePin(8, 4); // After the first read.
        if (awake && !more && millis() >= awake + 500) {
            more = true;
            pulsePin(8, 3);
        }
        if (millis() == 11500 && fw::sensor::requestPark()) parked = true;
        if (millis() == 12500 && fw::sensor::parked()) {
            sensorInvalidate();
            pulsePin(8, 500);
            awake = now_ms += 600000;
            fw::sensor::wake();
        }
    };
    bool ok;
    if (deep) {
        ok = workerFor(11400) && sen[0].visable && sen[0].sample == 0;
        sensorInvalidate();
        pulsePin(8, 500);
        awake = now_ms += 600000;
        ok &= workerFor(12000);
    } else
        ok = workerFor(602500 + 22500) && parked;
    const unsigned long read = sen[0].timeSample - awake;
    std::printf("deep=%d rain=%d sample=%g at %lu ms\n", deep, rain, sen[0].sample, read);
    // Awake again, the rain is read at once and the wind after the ten seconds that the first
    // rate needs. A cold start waits as long for both.
    if (rain) return ok && sen[0].visable && sen[0].sample == (deep ? 507 : 504);
    return ok && sen[0].visable && read >= 10000 && read < 11500 && isRate(sen[0].sample, 3);
}

} // namespace

bool testPulse(const std::string &test)
{
    if (test == "pulse_retry_first" || test == "pulse_retry_last")
        return sharedRetry(test == "pulse_retry_first");
    if (test == "pulse_light_sleep") return sleepAndWake(false, false);
    if (test == "pulse_light_sleep_rain") return sleepAndWake(false, true);
    if (test == "pulse_deep_sleep") return sleepAndWake(true, false);
    if (test == "pulse_deep_sleep_rain") return sleepAndWake(true, true);
    if (test == "pulse_retry_wrap") return retryAtWrap();
    if (test == "pulse_rain_set") return aggregateChange();
    if (test == "pulse_release_retry") return deferredRelease();
    if (test == "pulse_attach_retry") return failedAttachment();
    if (test == "pulse_rain_rebind") return rainAfterRebind();
    if (test == "pulse_adc_busy") return deferredAdc();
    if (test == "pulse_reconfigure") return reconfigure();
    if (test == "pulse_post_old_pin") return movePin(true, false);
    if (test == "pulse_post_pending") return movePin(true, true);
    if (test == "pulse_reload_old_pin") return movePin(false, false);
    if (test == "pulse_reload_enable") return enableInReady();
    if (test == "pulse_init_attempted") return interruptedInit();
    if (test == "pulse_reload_reenable") return reenable(false);
    if (test == "pulse_unavailable_reenable") return reenable(true);
    if (test == "pulse_calibration") return calibration();
    if (test == "pulse_swap") return swapPins();
    if (test == "pulse_first_receiver") return firstReceiver();
    if (test == "pulse_dedup") return deduplicate();
    if (test == "pulse_conflict") return conflict();
    if (test == "pulse_conflict_ready") return conflictInReady();
    if (test == "pulse_invalid_width") return invalidWidth();
    if (test == "pulse_other_channel") return preserveOtherChannel();
    return false;
}

} // namespace sensor_test
