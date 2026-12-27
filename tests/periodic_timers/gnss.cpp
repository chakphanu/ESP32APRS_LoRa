// The two schedules of taskGPS (src/gnss/task.cpp) on a simulated 32 bit millis().
#include "millis_timer.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>

static uint32_t now;
static uint32_t millis() { return now; }
#define log_d(...) ((void)0)
#define log_e(...) ((void)0)

static unsigned reports, syncs;
// The report of the status block is replaced by a count.
struct Date
{
    uint32_t ageMs = 0;
    uint32_t age() const { return ageMs; }
};
struct Gps
{
    Date date;
} static gps;
struct Utc
{
    unsigned Month = 1;
} static receivedUtc;
namespace fw::gnss {
static bool syncClock(const Utc &) { return ++syncs, false; }
} // namespace fw::gnss

static MillisTimer gnssTimeTimer;
static void timePass()
{
#include "gnss_time.inc"
}
static MillisTimer gnssStatusTimer;
static void statusPass()
{
#include "gnss_status.inc"
}

int main()
{
    // One pass each 10 ms, five minutes before and after the wrap.
    const uint32_t start = 0u - 300000;
    uint32_t lastReport = 0, lastSync = 0;
    for (uint32_t elapsed = 0; elapsed <= 600000; elapsed += 10)
    {
        now = start + elapsed;
        const unsigned reported = reports, synced = syncs;
        statusPass();
        timePass();
        if (reports != reported)
        {
            assert(!reported || elapsed - lastReport == 30000);
            lastReport = elapsed;
        }
        if (syncs != synced)
        {
            assert(!synced || elapsed - lastSync == 10000);
            lastSync = elapsed;
        }
    }
    assert(reports == 21 && syncs == 61);
    now += 10000;
    receivedUtc.Month = 0;
    timePass();
    receivedUtc.Month = 1;
    gps.date.ageMs = 1001;
    timePass();
    assert(syncs == 61);
    gps.date.ageMs = 1000;
    timePass();
    assert(syncs == 62);
    puts("GNSS schedule rollover tests passed");
}
