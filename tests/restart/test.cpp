// A planned restart lets the frame on air end and turns the radios off, but it comes in
// any case. The pins of the chip fall back at the restart.
#include <Arduino.h>
#include <LibAPRSesp.h>
#include <cassert>
#include <cstdint>
#include <esp_task_wdt.h>
#include <initializer_list>
#include "app/restart.h"
#include "config_persistence.h"

unsigned errorLogs = 0;
volatile bool systemRebootPending = false;

static uint32_t now, freeAt, fedAt, askedAt;
static bool paused, resting, watched;
struct Restarted {};

uint32_t millis() { return now; }
void delay(uint32_t ms) { now += ms; }
void APRS_resume() { assert(!radiosHeld); resting = false; }
void esp_restart() { throw Restarted{}; }
void fw::settings::pauseForShutdown() { paused = true; }
RestAnswer APRS_rest(RadioRest level)
{
    // First nobody may write to the flash, and no packet may follow the one on air.
    assert(paused && systemRebootPending && radiosHeld && level == RadioRest::Asleep);
    askedAt = now;
    if (int32_t(now - freeAt) < 0)
        return RestAnswer::OnAir;
    resting = true;
    return RestAnswer::Resting;
}
int esp_task_wdt_status(void *task)
{
    assert(!task);
    return watched ? ESP_OK : 0x105;
}
int esp_task_wdt_reset()
{
    assert(watched); // Otherwise it logs an error.
    fedAt = now;
    return ESP_OK;
}

// Returns the time until the restart.
static uint32_t restartWhile(uint32_t busyMs, uint32_t start)
{
    now = fedAt = start;
    freeAt = start + busyMs;
    paused = resting = systemRebootPending = false;
    errorLogs = 0;
    try
    {
        systemRestart("test");
    }
    catch (const Restarted &)
    {
        assert(systemRebootPending);
        assert(!watched || now - fedAt < 1000); // The limit is 5 s.
        return now - start;
    }
    assert(false);
    return 0;
}

int main()
{
    for (const uint32_t start : {1000u, UINT32_MAX - 3000})
        for (const bool web : {false, true}) // Its task is watched.
        {
            watched = web;
            assert(restartWhile(0, start) == 200 && resting && errorLogs == 1);
            // LoRa SF12 with 100 bytes.
            const uint32_t onAir = restartWhile(4000, start);
            assert(onAir >= 4200 && onAir < 4300 && resting && errorLogs == 1);
            const uint32_t never = restartWhile(1000000, start);
            assert(never >= 10200 && never < 10300 && !resting && errorLogs == 2);
        }
    // The cut of a buoy: no frame begins before the radios are released.
    watched = false;
    now = 0;
    freeAt = 4000;
    systemRebootPending = paused = true;
    resting = radiosHeld = false;
    restRadios();
    assert(resting && radiosHeld);
    releaseRadios();
    assert(!resting && !radiosHeld);
    puts("A planned restart waits for the radios, and not for ever");
}
