#include <cassert>
#include <cstdio>
#include <cstring>
#include "Arduino.h"
#include "freertos/task.h"
#include "config_persistence.h"
#include "core/chip.h"
#include "sensors/lifecycle.h"

struct Worker {};
static TaskHandle_t taskSensorHandle;
static Worker worker;
static int starts, stops, errors;
uint32_t now;
static unsigned ackAt, waited;
static bool writer, mutexAvailable = true;
static void (*onParkDelay)() = nullptr;
bool fw::settings::editsAvailable() { return mutexAvailable; }
fw::settings::Read::Read() : held(mutexAvailable && !writer) {}
fw::settings::Read::~Read() {}
void vTaskDelay(unsigned long ticks)
{
    now += ticks;
    if (onParkDelay)
    {
        const auto callback = onParkDelay;
        onParkDelay = nullptr;
        callback();
    }
    if (++waited == ackAt)
        assert(fw::sensor::acknowledgePark());
}
static bool fail;
#undef log_e
#define log_e(...) (++errors)
static void taskSensor(void *) {}
int xTaskCreatePinnedToCore(void (*fn)(void *), const char *name, int stack,
                                   void *arg, int priority, TaskHandle_t *out, int core)
{
    assert(fn == taskSensor && !strcmp(name, "taskSensor") && !arg);
    assert(!*out && starts == stops);
#ifdef __XTENSA__
    assert(stack == 3584 && priority == 1 && core == 1);
#else
    assert(stack == 3072 && priority == 4 && core == 0);
#endif
    // C3 can schedule the new worker before the creating call returns.
    assert(fw::sensor::requestPark());
    fw::sensor::cancelPark();
    if (fail) { *out = &worker; return 0; }
    *out = &worker;
    ++starts;
    return pdPASS;
}
void vTaskDelete(TaskHandle_t handle)
{
    assert(handle == &worker && starts == stops + 1);
    assert(fw::sensor::parked());
    ++stops;
}
static int withdrawals = 0;
namespace fw::sensor {
void withdrawSnapshots()
{
    assert(!taskSensorHandle && parked());
    assert(stops == ++withdrawals);
}
}
#include "lifecycle.inc"

static void handoff()
{
    using namespace fw::sensor;
    prepareStart();
    assert(!parkRequested());
    assert(requestPark() && parkRequested());
    cancelPark();
    assert(!parkRequested() && !acknowledgePark() && !parked());
    assert(requestPark() && acknowledgePark());
    cancelPark();
    assert(!parked() && !waitAtBoundary());

    // A late acknowledgement cannot be adopted by the next request.
    now = UINT32_MAX - 20;
    waited = 0;
    ackAt = 120;
    {
        ParkClaim claim;
        assert(!claim && now == 99 && !parked());
    }
    waited = 0;
    ackAt = 119;
    {
        ParkClaim claim;
        assert(claim && parked());
    }
    assert(!parked());
    assert(requestPark() && acknowledgePark());
    wake();
    assert(waitAtBoundary() && !parked()); // Wake before the worker waits.
    assert(!waitAtBoundary());           // Wake is consumed exactly once.
    assert(requestPark() && acknowledgePark());
    onParkDelay = [] { cancelPark(); };
    assert(!waitAtBoundary() && !parked());
    stopped();

    bool reset = false;
    const auto take = [&] {
        const fw::settings::Read read;
        return takeReset(read, reset);
    };
    writer = true;
    requestReset();
    assert(!take());
    requestReset();
    writer = false;
    assert(take() && reset);
    assert(take() && !reset);
    mutexAvailable = false;
    assert(take() && !reset);
    mutexAvailable = true;
}

int main()
{
    handoff();
    assert(!stopSensorTask());
    for (int i = 0; i < 1000; ++i)
    {
        startSensorTask();
        startSensorTask();
        assert(taskSensorHandle == &worker && starts == i + 1);
        assert(!stopSensorTask()); // Never delete a running worker.
        assert(fw::sensor::requestPark() && fw::sensor::acknowledgePark());
        assert(stopSensorTask());
        assert(!stopSensorTask());
        assert(!taskSensorHandle && stops == starts);
    }
    fail = true;
    startSensorTask();
    assert(!taskSensorHandle && errors == 1);
    assert(!stopSensorTask() && !fw::sensor::requestPark());
    fail = false;
    startSensorTask();
    assert(starts == 1001 && taskSensorHandle == &worker && withdrawals == stops);
    assert(fw::sensor::requestPark() && fw::sensor::acknowledgePark());
    assert(stopSensorTask());
    printf("Sensor task lifecycle passed: stack=%d, 1000 cycles, failed create and retry, timeout/cancel/wake and reset\n",
           STACK_TASK_SENSOR);
}
