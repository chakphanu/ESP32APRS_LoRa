#include "RadioPolicy.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace fw::radio;

static void checkFreeAndFailedScans()
{
    CadGate gate;
    assert(!gate.deferred(0) && !gate.deferred(UINT32_MAX));
    assert(gate.beforeScan(1000) == CadStep::Scan);
    assert(gate.afterScan(CadScan::Free, 0, 0));
    // A free scan clears the wait, so the next frame starts a new 3 s window.
    assert(gate.beforeScan(9000) == CadStep::Scan);
    assert(gate.afterScan(CadScan::Failed, 0, 0));
    assert(!gate.deferred(9000));
}

static void checkBusyBackoffAndGiveUp()
{
    CadGate gate;
    assert(gate.beforeScan(1000) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, 1001, 200));
    assert(gate.deferred(1001) && gate.deferred(1200));
    assert(gate.beforeScan(1200) == CadStep::Wait);
    assert(!gate.deferred(1201));
    assert(gate.beforeScan(1201) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, 1201, 800));
    assert(gate.beforeScan(2001) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, 2001, 800));
    assert(gate.beforeScan(2801) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, 2801, 400));
    // 3,999 - 1,000 is still inside the window; 4,000 is not.
    assert(gate.beforeScan(3201) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, 3201, 798));
    assert(gate.beforeScan(3999) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, 3999, 1));
    assert(gate.beforeScan(4000) == CadStep::GiveUp);
    assert(!gate.deferred(4000) && gate.beforeScan(4000) == CadStep::Scan);
}

static void checkWrap()
{
    CadGate gate;
    const uint32_t start = UINT32_MAX - 100;
    assert(gate.beforeScan(start) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, start, 300));
    assert(gate.deferred(start + 299u) && !gate.deferred(start + 300u));
    // A deadline that lands on zero is stored as one: zero means no backoff.
    CadGate zero;
    assert(zero.beforeScan(5) == CadStep::Scan);
    assert(!zero.afterScan(CadScan::Busy, UINT32_MAX - 199, 200));
    assert(zero.deferred(UINT32_MAX) && !zero.deferred(1));
    // The wait window also spans the wrap.
    CadGate wait;
    assert(wait.beforeScan(UINT32_MAX - 1000) == CadStep::Scan);
    assert(!wait.afterScan(CadScan::Busy, UINT32_MAX - 1000, 1));
    assert(wait.beforeScan(1998) == CadStep::Scan);
    assert(!wait.afterScan(CadScan::Busy, 1998, 1));
    assert(wait.beforeScan(1999) == CadStep::GiveUp);
    wait.reset();
    assert(!wait.deferred(0));
}

static void checkDeadlines()
{
    assert(deadlinePassed(100, 100) && !deadlinePassed(99, 100));
    assert(deadlinePassed(5, UINT32_MAX - 5) && !deadlinePassed(UINT32_MAX - 6, UINT32_MAX - 5));
    assert(!deadlinePassed(UINT32_MAX - 5, 5));
    assert(listenWindowMs(true) == 60000 && listenWindowMs(false) == 900000);
    assert(txHoldMs == 100 && txFifoPrimeMs == 10);
    assert(cadBackoffMinMs == 200 && cadBackoffMaxMs == 800 && cadWaitTimeoutMs == 3000);
}

static void checkAsyncTx()
{
    assert(asyncTxProgress(true, 0, 0) == TxProgress::Done);
    assert(asyncTxProgress(true, 99999, 0) == TxProgress::Done);
    assert(asyncTxProgress(false, 30000, 0) == TxProgress::Sending);
    assert(asyncTxProgress(false, 30001, 0) == TxProgress::TimedOut);
    assert(asyncTxProgress(false, 29999, UINT32_MAX) == TxProgress::Sending);
    assert(asyncTxProgress(false, 30000, UINT32_MAX) == TxProgress::TimedOut);
}

static void checkScanLimit()
{
    // Measured on an SX1262 at SF12 and 125 kHz: 68 ms free, 101 ms detected.
    static_assert(cadScanLimitMs(12, 125) == 534);
    static_assert(cadScanLimitMs(7, 500) == 14);
    static_assert(cadScanLimitMs(12, 7.8f) == 8411 || cadScanLimitMs(12, 7.8f) == 8412);
    CadGate gate;
    gate.setScanLimit(534);
    gate.reset();
    assert(gate.scanLimitMs() == 534);
}

// Against the formulas of the data sheets: never less than the frame needs, and not
// so much that a chip which lost the end keeps its PA on for long.
static void checkTxLimit()
{
    for (int sf = 5; sf <= 12; sf++)
        for (const float khz : {7.8f, 62.5f, 125.0f, 500.0f, 1625.0f})
            for (int cr = 5; cr <= 8; cr++)
                for (const int preamble : {8, 255})
                    for (int bytes = 1; bytes <= 255; bytes++)
                    {
                        const double symbolMs = (1 << sf) / khz;
                        const bool optimized = symbolMs >= 16, low = sf < 7;
                        const double bits = 8 * bytes - 4 * sf + (low ? 0 : 8) + 16 + 20;
                        const double blocks = std::ceil(std::max(bits, 0.0) / (4 * (optimized ? sf - 2 : sf)));
                        const double onAir = (preamble + (low ? 6.25 : 4.25) + 8 + blocks * cr) * symbolMs;
                        const double limit = loraTxLimitMs(bytes, sf, khz, preamble);
                        assert(limit >= onAir * 1.5 + 990 && limit <= onAir * 6 + 1000 + 60 * symbolMs);
                    }
    static_assert(loraTxLimitMs(255, 12, 125, 8) > 9000 && loraTxLimitMs(255, 12, 125, 8) < 25000);
    static_assert(fskTxLimitMs(255, 9.6f, 32) == 1343);
    static_assert(fskTxLimitMs(1, 0.6f, 255) == 1977);
}

// Between two SX1262 a preamble of 8 bits was heard in 0 of 40 frames, one of 16 to
// 32 in 15 of 16.
static void checkFskPreamble()
{
    for (int stored = 0; stored <= 255; stored++)
    {
        assert(fskPreambleBits(stored, false) == (stored > 32 ? stored : 32));
        assert(fskPreambleBits(stored, true) == 32); // The most that an SX128x has.
    }
}

int main()
{
    checkTxLimit();
    checkFskPreamble();
    checkScanLimit();
    checkFreeAndFailedScans();
    checkBusyBackoffAndGiveUp();
    checkWrap();
    checkDeadlines();
    checkAsyncTx();
    puts("Radio policy passed");
    return 0;
}
