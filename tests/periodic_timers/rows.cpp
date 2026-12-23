// The read schedule of a sensor row (src/sensors/rows.cpp) across the wrap of millis().
#include "rows.h"
#include <assert.h>
#include <initializer_list>
#include <stdio.h>

using fw::sensor::finishRead;
using fw::sensor::isDue;
using fw::sensor::resetRow;

int main()
{
    for (uint32_t period : {1u, 10u, 60u, 65535u})
    {
        for (uint32_t before : {0u, 1u, 7u, 999u, 5000u, 29999u, 60000u, 70000000u})
        {
            SensorData row{};
            const uint32_t read = 0u - before;
            finishRead(row, period, true, read);
            const uint32_t wait = period * 1000;
            assert(!isDue(row, read) && !isDue(row, read + wait / 2) && !isDue(row, read + wait));
            assert(isDue(row, read + wait + 1) && isDue(row, read + wait + 5000));
            // A scan that began before the read ended does not find it due.
            assert(!isDue(row, read - 5000));
            // Not read for weeks: still due. Only the last day and a half of the 49.7 days
            // of the clock looks like a schedule ahead.
            for (uint32_t days : {1, 10, 25, 40, 48})
                assert(isDue(row, read + wait + days * 86400000u));
        }
    }
    SensorData row{};
    resetRow(row, false, 0u - 5000);
    assert(!isDue(row, 0u - 5000) && !isDue(row, 5000) && isDue(row, 5001));
    finishRead(row, 60, false, 0u - 100);
    assert(!isDue(row, 29900) && isDue(row, 29901));
    // A row that was never scheduled is due, as before.
    row = {};
    assert(!isDue(row, 0) && isDue(row, 1) && isDue(row, 0x80000000u));
    puts("Sensor schedule rollover tests passed");
}
