#include <cassert>
#include <cstdio>
#include <cstdint>
#include <initializer_list>

#include "Arduino.h"
#include "freertos/task.h"
#include "config_persistence.h"
#include "sensors/lifecycle.h"

#include "../../include/sensor.h"
#include "../../src/sensors/inputs.h"

static SensorInputs config{}, activeInputs{};
static bool inputsReceived = false;
SensorData sen[SENSOR_NUMBER];

enum class Stage { Delay, FanInit, Driver0, Driver1, Init, Fan, Row0, Row1 };
enum class Action { Busy, Cancel, Wake, FullReset, Post, Writer, NoMutex };
static Stage target;
static Action action;
static bool active, targeted, handled, writer, lock0, mutexAvailable, reader;
static unsigned initializations, fullInitializations, row1Calls, row0Calls;
static unsigned delayCalls, snapshotSum, snapshotTick, saves, writerTicks, driver0Calls, driver1Calls, fanWhileBusy;
static bool saved, pwr_status = true;
uint32_t now;
struct End {};

fw::settings::SerialSettings fw::settings::serialSettings() { return config.serial; }

bool fw::settings::editsAvailable() { return mutexAvailable; }
fw::settings::Read::Read() : held(mutexAvailable && !writer && !reader)
{
    if (held) reader = true;
}
fw::settings::Read::~Read() { if (held) reader = false; }

namespace fw::settings {
class Edit
{
public:
    Edit() { assert(!writer); writer = true; }
    bool save()
    {
        bool reset = false;
        {
            const Read read;
            assert(writer && !fw::sensor::takeReset(read, reset));
        }
        writer = false;
        ++saves;
        return false;
    }
};
}

void sendSaveResult(void *, bool result) { saved = result; }
void postReset()
{
    fw::settings::Edit edit;
    void *request = nullptr;
#include "post.inc"
}

#include "runtime.inc"

void barrier(Stage stage)
{
    assert(!active && !reader && !fw::sensor::parked() && pwr_status);
    active = true;
    if (!targeted && target == stage)
    {
        targeted = true;
        if (action == Action::Busy)
        {
            const uint32_t start = now;
            fw::sensor::ParkClaim claim;
            assert(!claim && now - start == 120 && active && pwr_status);
            assert(!fw::sensor::parked());
            handled = true;
        }
        else if (action == Action::Post)
        {
            postReset();
            postReset();
            handled = true;
        }
        else if (action == Action::Writer)
        {
            writer = true;
            writerTicks = 3;
            handled = true;
        }
        else if (action == Action::NoMutex)
            handled = true;
        else
            assert(fw::sensor::requestPark());
    }
    active = false;
}

void vTaskDelay(unsigned long ticks)
{
    now += ticks;
    if (ticks == 1)
    {
        assert(active && !fw::sensor::parked());
        return;
    }
    if (fw::sensor::parked())
    {
        // All driver resources must be free at the actual worker ACK.
        assert(targeted && !active && !lock0 && !handled);
        handled = true;
        if (target == Stage::Row0)
        {
            assert(sen[0].timeTick > now - ticks && row1Calls == 0);
            snapshotSum = sen[0].sum;
            snapshotTick = sen[0].timeTick;
        }
        if (action == Action::Cancel)
            fw::sensor::cancelPark();
        else
        {
            sensorInvalidate();
            assert(!sen[0].visable && sen[0].timeSample == 0);
            if (action == Action::FullReset)
            {
                postReset();
                postReset();
                assert(!saved && saves == 2);
            }
            fw::sensor::wake();
        }
        return;
    }
    if (writer && writerTicks && --writerTicks == 0)
        writer = false;
    if (ticks == 1000)
        barrier(Stage::Delay);
    if (++delayCalls > 400)
        throw End{};
    if (handled && target == Stage::Row0 && action != Action::Busy && row1Calls > 0)
        throw End{};
}

void driverInit(Stage stage)
{
    // The board now starts controllers before the worker. An initialization
    // barrier represents a complete vendor transaction under its lease.
    assert(!lock0);
    lock0 = true;
    if (stage == Stage::Driver0) ++driver0Calls;
    else ++driver1Calls;
    barrier(stage);
    lock0 = false;
}

void fanInit() { barrier(Stage::FanInit); }
void fanTask()
{
    if (writer) ++fanWhileBusy;
    barrier(Stage::Fan);
}
bool sensorInit(const SensorInputs &, bool reset, SensorInitProgress &progress)
{
    barrier(Stage::Init);
    driverInit(Stage::Driver0);
#if SOC_I2C_NUM > 1
    driverInit(Stage::Driver1);
#endif
    ++initializations;
    fullInitializations += reset;
    resetRuntime(reset);
    if (handled && target == Stage::Row0 && action == Action::Wake)
        assert(!reset && sen[0].sum == snapshotSum && sen[0].timeTick == snapshotTick);
    if (handled && target == Stage::Row0 && action == Action::FullReset)
        assert(reset && sen[0].sum == 0 && sen[0].counter == 0);
    progress = {0, false, reset};
    return true;
}
bool getSensor(const SensorInputs &, int i)
{
    assert(!writer);
    if (action == Action::Post && handled)
        assert(fullInitializations == 2);
    if (i == 0)
        ++row0Calls;
    else
        ++row1Calls;
    barrier(i == 0 ? Stage::Row0 : Stage::Row1);
    ++sen[i].sum;
    ++sen[i].counter;
    sen[i].visable = true;
    sen[i].timeSample = now;
    return true;
}
void dispSensor(const SensorInputs &) {}

#include "worker.inc"

void run(Stage stage, Action mode)
{
    target = stage;
    action = mode;
    active = targeted = handled = writer = lock0 = false;
    mutexAvailable = mode != Action::NoMutex;
    initializations = fullInitializations = row1Calls = row0Calls = delayCalls = saves = now = 0;
    writerTicks = driver0Calls = driver1Calls = fanWhileBusy = 0;
    config = SensorInputs{};
    config.i2c_enable = true;
    config.i2c1_enable = true;
    for (int i = 0; i < 2; ++i)
    {
        config.sensor[i].enable = true;
        config.sensor[i].samplerate = 1;
    }
    for (auto &row : sen) row = SensorData{};
    inputsReceived = false;
    fw::sensor::prepareStart();
    try { taskSensor(nullptr); }
    catch (const End &) {}
    assert(targeted && handled && !active && !lock0 && !fw::sensor::parked());
    assert(row0Calls && row1Calls);
    assert(fullInitializations >= 1);
    if (mode == Action::Busy || mode == Action::Cancel)
        assert(initializations == 1 && fullInitializations == 1);
    if (stage == Stage::Row0 && mode == Action::Wake)
        assert(initializations == 2 && fullInitializations == 1);
    if (stage == Stage::Row0 && mode == Action::FullReset)
        assert(initializations == 2 && fullInitializations == 2);
    if (mode == Action::Post)
        assert(initializations == 2 && fullInitializations == 2);
    if (mode == Action::Writer)
    {
        assert(driver0Calls == 1 && driver1Calls == (SOC_I2C_NUM > 1 ? 1u : 0u));
#ifdef T_BEAM_S3_1W
        assert(fanWhileBusy > 0);
#endif
    }
    if (mode == Action::NoMutex)
        assert(initializations == 1);
    fw::sensor::stopped();
}

int main()
{
    const Stage stages[] = {Stage::Delay, Stage::Driver0, Stage::Init, Stage::Row0, Stage::Row1,
#if SOC_I2C_NUM > 1
                            Stage::Driver1,
#endif
#if defined(T_BEAM_S3_1W)
                            Stage::FanInit, Stage::Fan,
#endif
    };
    unsigned cases = 0;
    for (Stage stage : stages)
        for (Action mode : {Action::Busy, Action::Cancel, Action::Wake})
        {
            run(stage, mode);
            ++cases;
        }
    run(Stage::Row0, Action::FullReset);
    run(Stage::Row0, Action::Post);
    run(Stage::Row0, Action::Writer);
    run(Stage::Init, Action::Post);
#if defined(T_BEAM_S3_1W)
    run(Stage::Fan, Action::Post);
    run(Stage::Fan, Action::Writer);
    cases += 2;
#endif
    run(SOC_I2C_NUM > 1 ? Stage::Driver1 : Stage::Driver0, Action::Writer);
    run(Stage::Init, Action::NoMutex);
    printf("Sensor worker boundaries passed: %u cases incl. POST reset, warm runtime and full reset\n", cases + 6);
}
