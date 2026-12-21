#include <cassert>
#include <cstdio>
#include <cstdint>
#include <initializer_list>

#include "Arduino.h"
#include "freertos/task.h"
#include "config_persistence.h"
#include "sensors/lifecycle.h"

constexpr int SENSOR_NUMBER = 2;
struct SensorConfig { bool enable = true; unsigned samplerate = 1; const char *parm = "test"; };
struct Settings
{
    SensorConfig sensor[SENSOR_NUMBER];
    bool i2c_enable = true, i2c1_enable = true;
    int i2c_sda_pin = 1, i2c_sck_pin = 2, i2c_freq = 100000;
    int i2c1_sda_pin = 3, i2c1_sck_pin = 4, i2c1_freq = 100000;
} config;
struct Runtime
{
    unsigned counter = 0, sum = 0, timeAvg = 0;
    unsigned long timeTick = 0, timeSample = 0;
    bool visable = false;
} sen[SENSOR_NUMBER];

enum class Stage { Delay, FanInit, Wire0, Wire1, Init, Fan, Row0, Row1 };
enum class Action { Busy, Cancel, Wake, FullReset, Post, Writer, NoMutex };
static Stage target;
static Action action;
static bool active, targeted, handled, writer, lock0, mutexAvailable;
static unsigned initializations, fullInitializations, row1Calls, row0Calls;
static unsigned delayCalls, snapshotSum, snapshotTick, saves, writerTicks, wire0Calls, wire1Calls, fanWhileBusy;
static bool saved, pwr_status = true;
uint32_t now;
struct End {};

bool fw::settings::editsAvailable() { return mutexAvailable; }
fw::settings::Read::Read() : held(mutexAvailable && !writer) {}
fw::settings::Read::~Read() {}

namespace fw::settings {
class Edit
{
public:
    Edit() { assert(!writer); writer = true; }
    bool save()
    {
        bool reset = false;
        assert(writer && !takeReset(reset));
        writer = false;
        ++saves;
        return false;
    }
private:
    static bool takeReset(bool &reset) { return fw::sensor::takeReset(reset); }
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
    assert(!active && !fw::sensor::parked() && pwr_status);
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

bool i2c0_lock() { assert(!lock0); lock0 = true; return true; }
void i2c0_unlock() { assert(lock0); lock0 = false; }
struct Bus
{
    Stage stage;
    void begin(int, int, int)
    {
        if (stage == Stage::Wire0) ++wire0Calls;
        else ++wire1Calls;
        barrier(stage);
    }
} Wire{Stage::Wire0}, Wire1{Stage::Wire1};

void fanInit() { barrier(Stage::FanInit); }
void fanTask()
{
    if (writer) ++fanWhileBusy;
    barrier(Stage::Fan);
}
void sensorInit(bool reset)
{
    barrier(Stage::Init);
    ++initializations;
    fullInitializations += reset;
    resetRuntime(reset);
    if (handled && target == Stage::Row0 && action == Action::Wake)
        assert(!reset && sen[0].sum == snapshotSum && sen[0].timeTick == snapshotTick);
    if (handled && target == Stage::Row0 && action == Action::FullReset)
        assert(reset && sen[0].sum == 0 && sen[0].counter == 0);
}
bool getSensor(int i)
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
void dispSensor() {}

#include "worker.inc"

void run(Stage stage, Action mode)
{
    target = stage;
    action = mode;
    active = targeted = handled = writer = lock0 = false;
    mutexAvailable = mode != Action::NoMutex;
    initializations = fullInitializations = row1Calls = row0Calls = delayCalls = saves = now = 0;
    writerTicks = wire0Calls = wire1Calls = fanWhileBusy = 0;
    sen[0] = Runtime{};
    sen[1] = Runtime{};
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
        assert(wire0Calls == 1 && wire1Calls == (SOC_I2C_NUM > 1 ? 1u : 0u));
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
    const Stage stages[] = {Stage::Delay, Stage::Wire0, Stage::Init, Stage::Row0, Stage::Row1,
#if SOC_I2C_NUM > 1
                            Stage::Wire1,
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
    run(SOC_I2C_NUM > 1 ? Stage::Wire1 : Stage::Wire0, Action::Writer);
    run(Stage::Init, Action::NoMutex);
    printf("Sensor worker boundaries passed: %u cases incl. POST reset, warm runtime and full reset\n", cases + 6);
}
