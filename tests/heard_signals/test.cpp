#include "aprs/heard_signals.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace fw::aprs;

static rfRxInfoType signal(uint8_t rfch, float rssi, float snr, uint32_t airtimeMs = 0)
{
    return {rfch, rssi, snr, 0, airtimeMs, 0, true};
}

static void statistics()
{
    HeardSignal table[3]{};
    assert(!findSignal(table, 3, "W1AW", 1));
    noteSignal(table, 3, "W1AW", signal(1, -90.5f, 5.25f, 400), false);
    noteSignal(table, 3, "W1AW", signal(1, -101.3f, -7.5f, 500), false);
    noteSignal(table, 3, "W1AW", signal(1, -80, 9, 0), false);
    // The signal of a digipeater is counted, but not in the values.
    noteSignal(table, 3, "W1AW", signal(1, -20, 12, 600), true);
    const HeardSignal *entry = findSignal(table, 3, "W1AW", 1);
    assert(entry && !std::strcmp(entry->call, "W1AW") && entry->rfch == 1);
    assert(entry->direct == 3 && entry->digipeated == 1);
    assert(entry->rssiMin10 == -1013 && entry->rssiMax10 == -800 && entry->rssiSum10 == -905 - 1013 - 800);
    assert(entry->snrMin4 == -30 && entry->snrMax4 == 36 && entry->snrSum4 == 21 - 30 + 36);
    assert(entry->airtimeMs == 1500);

    // A station heard only over a digipeater has no values of its own.
    noteSignal(table, 3, "K1ABC", signal(1, -60, 3), true);
    const HeardSignal *digi = findSignal(table, 3, "K1ABC", 1);
    assert(digi && !digi->direct && digi->digipeated == 1 && !digi->rssiSum10 && !digi->snrSum4);
    // Its first direct frame starts them, not the empty values.
    noteSignal(table, 3, "K1ABC", signal(1, -110, -3), false);
    assert(digi->rssiMin10 == -1100 && digi->rssiMax10 == -1100 && digi->snrMin4 == -12 && digi->snrMax4 == -12);
}

static void mixedModes()
{
    HeardSignal table[1]{};
    const HeardSignal &entry = table[0];
    const rfRxInfoType fsk{1, -105, 0, 0};
    noteSignal(table, 1, "A1A", fsk, false);
    assert(entry.direct == 1 && !entry.snrCount);
    noteSignal(table, 1, "A1A", signal(1, -90, -6), false);
    noteSignal(table, 1, "A1A", fsk, false);
    noteSignal(table, 1, "A1A", signal(1, -45, 12), true);
    assert(entry.direct == 3 && entry.digipeated == 1 && entry.rssiSum10 == -3000);
    assert(entry.snrCount == 1 && entry.snrMin4 == -24 && entry.snrMax4 == -24);
    noteSignal(table, 1, "A1A", signal(1, -90, 0), false);
    assert(entry.snrCount == 2 && entry.snrSum4 == -24 && !entry.snrMax4);
    noteSignal(table, 1, "B1B", fsk, false);
    assert(entry.direct == 1 && !entry.snrCount && !entry.snrSum4);
}

static void radiosAndCalls()
{
    HeardSignal table[4]{};
    noteSignal(table, 4, "W1AW", signal(1, -90, 5), false);
    noteSignal(table, 4, "W1AW", signal(2, -50, 1), false);
    noteSignal(table, 4, "W1AW-1", signal(1, -70, 1), false);
    assert(findSignal(table, 4, "W1AW", 1)->rssiSum10 == -900);
    assert(findSignal(table, 4, "W1AW", 2)->rssiSum10 == -500);
    assert(findSignal(table, 4, "W1AW-1", 1)->rssiSum10 == -700);
    assert(!findSignal(table, 4, "W1AW-1", 2) && !findSignal(table, 4, "W1A", 1));
    // Without a radio there is no signal.
    noteSignal(table, 4, "N0CALL", signal(0, -40, 1), false);
    assert(!findSignal(table, 4, "N0CALL", 0) && !table[3].rfch);
    // Ten characters are the longest call that a row keeps.
    noteSignal(table, 4, "HS5TQA-15", signal(1, -40, 1), false);
    assert(findSignal(table, 4, "HS5TQA-15", 1));
    noteSignal(nullptr, 4, "W1AW", signal(1, -90, 5), false);
    noteSignal(table, 0, "W1AW", signal(1, -90, 5), false);
}

static void manyFrames()
{
    HeardSignal table[1]{};
    for (unsigned i = 0; i < 40; ++i)
        noteSignal(table, 1, "W1AW", signal(1, -100.0f - i, 0, 1), false);
    const HeardSignal &entry = table[0];
    assert(entry.direct == 40 && entry.airtimeMs == 40);
    assert(entry.rssiMin10 == -1390 && entry.rssiMax10 == -1000);
}

static void replacement()
{
    HeardSignal table[3]{};
    // The clock is set while the table fills: the order of the frames counts.
    noteSignal(table, 3, "A1A", signal(1, -90, 0), false);
    noteSignal(table, 3, "B1B", signal(1, -90, 0), false);
    noteSignal(table, 3, "C1C", signal(1, -90, 0), false);
    noteSignal(table, 3, "A1A", signal(1, -90, 0), false);
    noteSignal(table, 3, "D1D", signal(1, -90, 0), false);
    assert(!findSignal(table, 3, "B1B", 1));
    const HeardSignal *fresh = findSignal(table, 3, "D1D", 1);
    assert(fresh && fresh->direct == 1);
    assert(findSignal(table, 3, "A1A", 1) && findSignal(table, 3, "C1C", 1));
}

static void limits()
{
    HeardSignal table[1]{};
    noteSignal(table, 1, "W1AW", signal(1, -5000, -100), false);
    noteSignal(table, 1, "W1AW", signal(1, 5000, 100), false);
    noteSignal(table, 1, "W1AW", signal(1, NAN, INFINITY), false);
    assert(table[0].rssiMin10 == INT16_MIN && table[0].rssiMax10 == INT16_MAX);
    assert(table[0].snrMin4 == INT8_MIN && table[0].snrMax4 == INT8_MAX);
    // No number gives 0, an infinity the end of the range.
    assert(table[0].rssiSum10 == int64_t{INT16_MIN} + INT16_MAX && table[0].snrSum4 == INT8_MIN + INT8_MAX + INT8_MAX);
}

static void digipeatedRule()
{
    assert(!hasDigipeated("W1AW>APRS,WIDE1-1:>x"));
    assert(hasDigipeated("W1AW>APRS,HS5TQA*,WIDE2-1:>x"));
    assert(hasDigipeated("W1AW>APRS,WIDE1*:>x"));
    // Only the header counts, also of a third-party packet.
    assert(!hasDigipeated("W1AW>APRS:a*b"));
    assert(!hasDigipeated("W1AW>APRS:}K1ABC>APRS,WIDE1*:>x"));
    assert(!hasDigipeated(""));
    assert(hasDigipeated("W1AW>APRS,A*"));
}

int main()
{
    statistics();
    mixedModes();
    radiosAndCalls();
    manyFrames();
    replacement();
    limits();
    digipeatedRule();
    static_assert(sizeof(HeardSignal) <= 180);
    std::printf("Heard signals passed, %zu bytes each\n", sizeof(HeardSignal));
}
