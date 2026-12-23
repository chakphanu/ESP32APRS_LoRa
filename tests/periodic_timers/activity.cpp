// src/app/power_activity.cpp on a simulated 32 bit millis(). Host only.
#include "app/power_activity.h"
#include "app/power_activity_internal.h"
#include "config/standby_delay.h"
#include <Arduino.h>
#include <assert.h>
#include <initializer_list>
#include <stdio.h>

uint32_t now;

// The questions of the power machine, asked every second.
static bool standbyDue() { return fw::power::standbyDue(); }
static bool wakeDue() { return fw::power::wakeDueA(); }

// Activity at start, then quiet: standby exactly after the delay, and it stays due.
static void checkStandby(uint32_t start, uint32_t wait)
{
    now = start;
    fw::power::initActivity(now, 60);
    fw::power::noteStandbyActivity(wait);
    for (uint32_t elapsed = 0; elapsed <= wait + 5000; elapsed += 1)
    {
        now = start + elapsed;
        assert(standbyDue() == (elapsed > wait));
    }
}

// A park of Mode A wakes after its time, not before and not never.
static void checkPark(uint32_t start, uint32_t sleepMs)
{
    now = start - 1001;
    fw::power::initActivity(now, 1);
    now = start;
    assert(fw::power::tryParkA(sleepMs));
    for (uint32_t elapsed = 0; elapsed <= sleepMs; elapsed += 1)
    {
        now = start + elapsed;
        assert(!wakeDue() && !fw::power::closeWakeA(false));
    }
    now = start + sleepMs + 1;
    assert(wakeDue() && fw::power::closeWakeA(false));
}

int main()
{
    for (uint32_t before = 0; before <= 12000; before += 7)
    {
        checkStandby(0u - before, 5000);
        checkPark(0u - before, 5000);
    }
    // A deadline that passed long ago is still passed.
    for (uint32_t days : {10, 25, 40, 49, 60})
    {
        now = 1000;
        fw::power::initActivity(now, 60);
        now += days * 86400000u;
        assert(standbyDue() && fw::power::tryParkA(5000));
    }
    // Activity of another task between the question and the lock puts the standby off.
    now = 1000;
    fw::power::initActivity(now, 1);
    now = 5000;
    beforeActivityLock = [] {
        ++now;
        fw::power::noteActivity();
    };
    assert(!standbyDue());
    puts("Power activity rollover tests passed");
}
