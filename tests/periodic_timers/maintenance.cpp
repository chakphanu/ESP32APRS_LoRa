// src/app/maintenance.cpp with a simulated clock that starts shortly before the wrap.
#include "millis_timer.h"
#include "regular_restart.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#define log_d(...) ((void)0)
#define log_e(...) ((void)0)

static uint32_t now;
static uint32_t millis() { return now; }
static unsigned stacks, batteries, recoveries, activities, restarts;
static uint32_t restartedAt;
static void logTaskStacks() { ++stacks; }
static void serviceBattery() { ++batteries; }
static void updatePowerActivity() { ++activities; }
static void systemRestart(const char *) { ++restarts, restartedAt = now; }
struct
{
    uint16_t reset_timeout;
} config{1};
struct
{
    uint32_t getFreeHeap() const { return 200000; }
} ESP;
namespace fw::board {
void serviceI2cRecovery() { ++recoveries; }
} // namespace fw::board
namespace fw::chip {
constexpr bool xtensa = true;
} // namespace fw::chip

#include "maintenance.inc"

int main()
{
    // The restart of one minute is counted from the first pass, so its end is past the wrap.
    for (uint32_t before = 0; before <= 80000; before += 5000)
    {
        const uint32_t boot = 0u - before;
        now = boot;
        maintenanceTimer = MillisTimer();
        initMaintenanceTimers();
        for (uint32_t elapsed = 10; elapsed <= 80000; elapsed += 10)
        {
            now = boot + elapsed;
            const unsigned seen = batteries;
            serviceMaintenance();
            assert(batteries == seen + (elapsed % 10000 == 0));
        }
    }
    // The statics of the function live across the runs above, so count them on one long run.
    stacks = batteries = recoveries = activities = restarts = 0;
    config.reset_timeout = 0;
    const uint32_t boot = UINT32_MAX - 3600000;
    now = boot;
    maintenanceTimer = MillisTimer();
    initMaintenanceTimers();
    for (uint32_t elapsed = 10; elapsed <= 7200000; elapsed += 10)
    {
        now = boot + elapsed;
        if (elapsed == 3590000)
            config.reset_timeout = 1; // Due 60 s later, after the wrap.
        const unsigned seen = restarts;
        serviceMaintenance();
        assert((restarts != seen) == (elapsed >= 3650000 && elapsed % 10000 == 0));
        if (elapsed == 3650000)
            assert(restartedAt < 60000);
    }
    assert(batteries == 720 && recoveries == 720 && activities == 720);
    assert(stacks >= 119 && stacks <= 121);
    puts("Maintenance rollover tests passed");
}
