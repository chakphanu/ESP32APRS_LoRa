#include <cassert>
#include <cstdio>
#include <cstdint>
#include <initializer_list>

#include "Arduino.h"
#include "freertos/task.h"
#include "config_persistence.h"
#include "sensors/lifecycle.h"
#include "sensors/snapshot.h"
int64_t esp_timer_get_time() { return int64_t(millis()) * 1000; }

#include "../../include/sensor.h"
#include "../../src/sensors/devices.h"
#include "../../src/sensors/pulse.h"
#include "config.h"
#include "board/bus_pins.h"

Configuration config{};
SensorData sen[SENSOR_NUMBER];

enum class Stage { Delay, FanInit, Driver0, Driver1, Init, Fan, Row0, Row1 };
enum class Action {
    Busy, Cancel, Wake, FullReset, Post, Writer, NoMutex,
    Shared, Empty, Partial, EmptyEdit, BootPost, PowerWait
};
static Stage target;
static Action action;
static bool active, targeted, handled, writer, lock0, mutexAvailable, reader;
static unsigned initializations, fullInitializations, row1Calls, row0Calls;
static unsigned setupCalls, prepareCalls, sampleTime;
static unsigned i2cInvalidations, i2cSyncs;
static bool i2cInputsCurrent;
static unsigned delayCalls, snapshotSum, snapshotTick, saves, writerTicks, driver0Calls, driver1Calls, fanWhileBusy;
static bool saved;
bool pwr_status = true;

bool scheduleAction()
{
    return action == Action::Shared || action == Action::Empty ||
           action == Action::Partial || action == Action::EmptyEdit;
}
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

void postReset()
{
    fw::settings::Edit edit;
    fw::sensor::requestReset();
    saved = edit.save();
}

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
        else if (action == Action::NoMutex || action == Action::BootPost ||
                 action == Action::PowerWait || scheduleAction())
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
            const auto lastSample = sen[0].timeSample;
            sensorInvalidate();
            assert(!sen[0].visable && sen[0].timeSample == lastSample);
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
    if (!pwr_status)
    {
        assert(action == Action::PowerWait && setupCalls == 0 && initializations == 0);
        if (now >= 300)
            pwr_status = true;
    }
    if (handled && scheduleAction())
        throw End{};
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

uint64_t fw::board::configuredControlPins() { return 0; }

namespace fw::sensor {

void invalidateI2cDevices()
{
    assert(!active && !reader && !lock0 && !parked());
    ++i2cInvalidations;
    i2cInputsCurrent = false;
}

void syncI2cInputs(const SensorInputs &inputs)
{
    assert(i2cInvalidations && !active && !reader && !lock0 && !parked());
    if (mutexAvailable)
        assert(inputs.sensor[1].address == config.sensor[1].address);
    assert(inputs.i2c_enable);
    ++i2cSyncs;
    i2cInputsCurrent = true;
}

PulsePlan planPulses(const SensorInputs &) { return {}; }
uint16_t changedPulseRows(const PulsePlan &) { return 0; }
bool releaseUnusedLogicInput(const SensorInputs &)
{
    assert(!active && !reader && !lock0);
    return true;
}
bool releaseChangedPulses(const PulsePlan &)
{
    assert(!active && !reader && !lock0);
    return true;
}
void restartPulseTimes() {}
bool tooEarlyForRate(const SensorInfo &, uint32_t) { return false; }
void bindPulseRows(const SensorInputs &, uint16_t)
{
    assert(!active && !reader && !lock0);
}

bool syncAdcInputs(const SensorInputs &)
{
    assert(!active && !reader && !lock0);
    return true;
}

void setupFixedSensors()
{
    ++setupCalls;
    if (action == Action::PowerWait)
        assert(now >= 1300 && pwr_status);
#ifdef T_BEAM_S3_1W
    barrier(Stage::FanInit);
#endif
}

void prepareModbus(const SensorInputs &) { ++prepareCalls; }

InitOutcome initializeDevice(const SensorInputs &, int row)
{
    assert(i2cInputsCurrent);
    if (row == 0)
    {
        if (action == Action::BootPost)
            assert(!resetRequested());
        ++initializations;
        const bool fullReset = sen[0].timeTick == now + 10000;
        fullInitializations += fullReset;
        if (handled && target == Stage::Row0 && action == Action::Wake)
            assert(!fullReset && sen[0].sum == snapshotSum && sen[0].timeTick == snapshotTick);
        if (handled && target == Stage::Row0 && action == Action::FullReset)
            assert(fullReset && sen[0].sum == 0 && sen[0].counter == 0);
        barrier(Stage::Init);
        driverInit(Stage::Driver0);
    }
#if SOC_I2C_NUM > 1
    else
        driverInit(Stage::Driver1);
#endif
    return InitOutcome::Succeeded;
}

bool portSupported(uint8_t) { return true; }
uint16_t sharedRetryTriggers(const SensorInputs &, int)
{
    // This fixture uses two independent simulated inputs.
    return 0;
}

uint16_t measurementTargets(const SensorInputs &, int row)
{
    if (row == 0 && action == Action::Shared)
        return 3;
    return uint16_t{1} << row;
}

uint16_t measurementTargets(const SensorInputs &inputs, int row, const SensorCore &,
                            uint32_t, uint16_t &)
{
    return measurementTargets(inputs, row);
}

bool Reading::publishRaw(int row, double raw, ReadingMode mode) const
{
    if (!accepts(row))
        return false;
    const auto &entry = inputs.sensor[row];
    return core_.apply(ticket_, row, entry.samplerate, entry.averagerate,
                       entry.eqns, mode, raw, millis());
}

bool readDevice(const Reading &reading)
{
    assert(!writer && i2cInputsCurrent);
    if (action == Action::Post && handled)
        assert(fullInitializations == 2);
    const int i = reading.trigger();
    if (i == 0)
        ++row0Calls;
    else
        ++row1Calls;
    barrier(i == 0 ? Stage::Row0 : Stage::Row1);
    if (i == 0 && scheduleAction())
    {
        sampleTime = millis();
        if (action == Action::EmptyEdit)
        {
            fw::settings::Edit edit;
            ++config.sensor[1].address;
            edit.save();
            return true;
        }
        if (action == Action::Empty)
            return true;
        assert(reading.publishRaw(i, 1));
        if (action == Action::Shared)
            assert(reading.publishRaw(1, 2));
        return action != Action::Partial;
    }
    assert(reading.publishRaw(i, 1));
    return true;
}

void dumpSensorData(const SensorInputs &) {}

} // namespace fw::sensor

void fanTask()
{
    if (writer) ++fanWhileBusy;
    barrier(Stage::Fan);
}

void run(Stage stage, Action mode)
{
    target = stage;
    action = mode;
    active = targeted = handled = writer = lock0 = false;
    setupCalls = prepareCalls = sampleTime = 0;
    i2cInvalidations = i2cSyncs = 0;
    i2cInputsCurrent = false;
    pwr_status = mode != Action::PowerWait;
    mutexAvailable = mode != Action::NoMutex;
    initializations = fullInitializations = row1Calls = row0Calls = delayCalls = saves = now = 0;
    writerTicks = driver0Calls = driver1Calls = fanWhileBusy = 0;
    config = Configuration{};
#ifdef OLED
    config.oled_enable = true; // Runs the bus alone.
#else
    config.i2c_enable = true;
#endif
    config.i2c1_enable = true;
    for (int i = 0; i < 2; ++i)
    {
        config.sensor[i].enable = true;
        config.sensor[i].samplerate = 1;
        config.sensor[i].averagerate = 60;
        config.sensor[i].eqns[1] = 1;
    }
    for (auto &row : sen) row = SensorData{};
    if (mode == Action::BootPost)
    {
        postReset();
        initModbus();
        assert(fw::sensor::resetRequested() && prepareCalls == 0);
    }
    fw::sensor::prepareStart();
    try { taskSensor(nullptr); }
    catch (const End &) {}
    assert(targeted && handled && !active && !lock0 && !fw::sensor::parked());
    const bool woke = mode == Action::Wake || mode == Action::FullReset;
    assert(i2cInvalidations == (woke ? 2U : 1U));
    assert(i2cSyncs > 0);
    if (mode == Action::EmptyEdit || mode == Action::Post)
        assert(i2cSyncs == 2);
    if (mode == Action::Busy || mode == Action::Cancel)
        assert(i2cSyncs == 1);
    assert(row0Calls);
    if (mode == Action::Shared || mode == Action::EmptyEdit)
        assert(row1Calls == 0);
    else
        assert(row1Calls);
    if (scheduleAction())
    {
        assert(row0Calls == 1 && initializations == 1);
        const auto &first = sen[0];
        const auto &second = sen[1];
        const bool empty = mode == Action::Empty || mode == Action::EmptyEdit;
        assert(first.visable == !empty);
        assert(first.timeTick == sampleTime + (mode == Action::Partial ? 30000 : 1000));
        if (!empty)
            assert(first.sample == 1 && first.counter == 1 && first.timeSample == sampleTime);
        if (mode == Action::Shared)
            assert(second.sample == 2 && second.visable && second.timeTick == sampleTime + 1000);
        if (mode == Action::EmptyEdit)
            assert(!second.visable && second.timeTick == sampleTime + 10000);
    }
    if (mode == Action::BootPost)
        assert(!fw::sensor::resetRequested() && initializations == 1);
    if (mode == Action::PowerWait)
        assert(setupCalls == 1 && initializations == 1);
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
    fw::sensor::withdrawSnapshots();
    fw::sensor::stopped();
}

int main()
{
    assert(fw::sensor::initializeSnapshots());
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
    run(Stage::Row0, Action::Shared);
    run(Stage::Row0, Action::Empty);
    run(Stage::Row0, Action::Partial);
    run(Stage::Row0, Action::EmptyEdit);
    run(Stage::Init, Action::BootPost);
    run(Stage::Delay, Action::PowerWait);
    printf("Sensor worker boundaries passed: %u cases incl. reset, warm runtime, schedule and boot\n", cases + 12);
}
