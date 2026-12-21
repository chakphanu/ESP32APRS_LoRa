#include "board/battery_state.h"
#include "battery_state_internal.h"
#include <freertos/FreeRTOS.h>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <thread>

float VBat = 3.75F, TempNTC = 25.0F;
bool VBat_Flag = true, VbatRead = true;

using namespace fw::board;

static portMUX_TYPE *owner;
static thread_local unsigned entries;

static void checkOwner(portMUX_TYPE *mux)
{
    if (!owner)
        owner = mux;
    assert(owner == mux);
    ++entries;
    insideCriticalLock = checkOwner;
}

static void checkSnapshots()
{
    insideCriticalLock = checkOwner;
    // Replace the live values immediately after the read releases its lock.
    afterActivityLock = [] {
        beginBatteryMaintenance(true);
        publishSensorVoltage(3.25F);
    };
    const auto retained = batterySnapshot();
    assert(owner && !activityLocked && !afterActivityLock);
    assert(retained.voltage == 3.75F && retained.maintenanceValid);
    const auto reading = batterySnapshot();
    assert(reading.voltage == 3.25F && !reading.maintenanceValid && !VbatRead);
    publishMaintenanceVoltage(4.0F);
    publishSensorVoltage(3.5F);
    const auto updated = batterySnapshot();
    assert(updated.voltage == 3.5F && updated.maintenanceValid);
    beginBatteryMaintenance(false);
    assert(VbatRead && !batterySnapshot().maintenanceValid);
    afterActivityLock = [] { publishNtcTemperature(35.0F); };
    assert(ntcTemperature() == 25.0F && ntcTemperature() == 35.0F);
    assert(!activityLocked && entries == 12);
}

static void checkConcurrentReaders()
{
    constexpr unsigned iterations = 20000;
    std::atomic<unsigned> ready{0};
    std::atomic<bool> start{false};
    const auto reader = [&] {
        insideCriticalLock = checkOwner;
        ++ready;
        while (!start.load())
            std::this_thread::yield();
        for (unsigned i = 0; i < iterations; ++i) {
            const auto battery = batterySnapshot();
            // A low sensor value is only published during invalidation.
            assert(battery.voltage == 3.5F || battery.voltage == 4.0F);
            assert(!battery.maintenanceValid || battery.voltage == 4.0F);
            const float ntc = ntcTemperature();
            assert(ntc == 25.0F || ntc == 35.0F);
        }
        assert(entries == iterations * 2 && !activityLocked);
    };
    std::thread web(reader);
    std::thread telemetry(reader);
    while (ready.load() != 2)
        std::this_thread::yield();
    const unsigned before = entries;
    start = true;
    for (unsigned i = 0; i < iterations; ++i) {
        beginBatteryMaintenance(true);
        publishSensorVoltage(3.5F);
        publishNtcTemperature(i % 2 ? 25.0F : 35.0F);
        publishMaintenanceVoltage(4.0F);
    }
    assert(entries - before == iterations * 4 && !activityLocked);
    web.join();
    telemetry.join();
    assert(batterySnapshot().maintenanceValid && !VbatRead);
}

int main()
{
    checkSnapshots();
    checkConcurrentReaders();
    std::puts("Retained battery and NTC snapshots passed");
}
