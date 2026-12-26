#include "rx_load.h"
#include <cassert>
#include <cstdio>

using fw::radio::RxLoad;

static constexpr uint32_t minute = 60000;

static void window()
{
    RxLoad load;
    auto seen = load.read(0);
    assert(!seen.airtimeMs && seen.airtimeKnown && !seen.crcErrors);
    load.add(1000, 400, false);
    load.add(2000, 500, true);
    seen = load.read(3000);
    assert(seen.airtimeMs == 900 && seen.airtimeKnown && seen.crcErrors == 1);
    // A frame of each 5 minutes: 12 of them are kept.
    for (uint32_t i = 1; i < 12; ++i)
        load.add(i * 5 * minute, i, false);
    assert(load.read(59 * minute).airtimeMs == 900 + 66);
    // The first 5 minutes leave with the 13th bucket, the others one by one.
    assert(load.read(60 * minute).airtimeMs == 66);
    assert(load.read(65 * minute).airtimeMs == 65);
    assert(load.read(70 * minute).airtimeMs == 63);
    assert(load.read(115 * minute - 1).airtimeMs == 11);
    assert(load.read(115 * minute).airtimeMs == 0);
    // The errors count since the start.
    assert(load.read(1000 * minute).crcErrors == 1);
    load.add(1000 * minute, 7, false);
    assert(load.read(1000 * minute).airtimeMs == 7);
}

static void unknownAirtime()
{
    RxLoad load;
    load.add(0, 0, false);
    auto seen = load.read(0);
    assert(!seen.airtimeKnown && !seen.airtimeMs);
    // With one known frame the sum is a lower bound.
    load.add(5 * minute, 300, false);
    seen = load.read(5 * minute);
    assert(seen.airtimeKnown && seen.airtimeMs == 300);
    // An unknown frame is forgotten with its bucket.
    assert(load.read(60 * minute).airtimeKnown && load.read(60 * minute).airtimeMs == 300);
    seen = load.read(65 * minute);
    assert(seen.airtimeKnown && !seen.airtimeMs);
    load.add(66 * minute, 0, true);
    seen = load.read(66 * minute);
    assert(!seen.airtimeKnown && seen.crcErrors == 1);
}

static void clockWrap()
{
    RxLoad load;
    const uint32_t before = UINT32_MAX - 2 * minute;
    load.add(before, 100, false);
    load.add(before + 3 * minute, 200, false); // millis() has wrapped.
    assert(load.read(before + 4 * minute).airtimeMs == 300);
    assert(load.read(before + 120 * minute).airtimeMs == 0);
}

int main()
{
    window();
    unknownAirtime();
    clockWrap();
    std::puts("RX load passed");
}
