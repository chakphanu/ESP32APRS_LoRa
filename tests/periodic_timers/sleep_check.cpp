// The pace of the sleep check of the power machine across the wrap of millis().
#include <assert.h>
#include <atomic>
#include <stdint.h>
#include <stdio.h>

static std::atomic<uint32_t> timeSleep{0};
static uint32_t now;
static uint32_t millis() { return now; }

#include "claim_sleep_check.inc"

// loop() asks every step milliseconds: once a second, never silent and never a burst.
static void checkPace(uint32_t start, uint32_t step)
{
    now = start;
    timeSleep = start - 1;
    uint32_t next = 0, last = start;
    assert(claimSleepCheck(next) && next == start + 1000);
    for (uint32_t elapsed = step; elapsed <= 10000; elapsed += step)
    {
        now = start + elapsed;
        if (claimSleepCheck(next))
        {
            assert(uint32_t(now - last) > 1000);
            assert(next == now + 1000 && timeSleep.load() == next);
            last = now;
        }
        assert(uint32_t(now - last) <= 1000 + step);
    }
}

int main()
{
    uint32_t next = 0;
    // Away from the wrap: due only after the deadline, never at it.
    now = 1;
    assert(claimSleepCheck(next) && next == 1001);
    now = 1001;
    assert(!claimSleepCheck(next));
    now = 1002;
    assert(claimSleepCheck(next) && next == 2002);

    const uint32_t steps[] = {1, 10, 17, 250};
    for (uint32_t step : steps)
        for (uint32_t before = 0; before <= 3000; ++before)
            checkPace(0u - before, step);

    // A tracker transmission stores millis() + 5000 (tx.cpp).
    for (uint32_t before = 0; before <= 7000; before += 1)
    {
        const uint32_t sent = 0u - before;
        timeSleep = sent + 5000;
        for (uint32_t elapsed = 0; elapsed <= 5000; elapsed += 10)
        {
            now = sent + elapsed;
            assert(!claimSleepCheck(next));
        }
        now = sent + 5001;
        assert(claimSleepCheck(next));
    }
    puts("Sleep check rollover tests passed");
}
