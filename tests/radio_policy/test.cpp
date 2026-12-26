#include "radio_policy.h"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <tuple>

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

static void checkBackoffAtDeadline()
{
    constexpr uint32_t starts[] = {0, 1000, UINT32_MAX - 1000, UINT32_MAX - 2999};
    for (const uint32_t start : starts)
    {
        CadGate gate;
        for (uint32_t elapsed = 0; elapsed < cadWaitTimeoutMs; elapsed += 10)
        {
            const uint32_t now = start + elapsed;
            const CadStep step = gate.beforeScan(now);
            if (elapsed % 740 == 0)
            {
                assert(step == CadStep::Scan);
                assert(!gate.afterScan(CadScan::Busy, now, 740));
            }
            else
                assert(step == CadStep::Wait);
        }
        const uint32_t due = start + cadWaitTimeoutMs;
        assert(gate.deferred(due - 1) && !gate.deferred(due));
        assert(gate.beforeScan(due) == CadStep::GiveUp);
        assert(gate.beforeScan(due) == CadStep::Scan);
        // A busy scan that ends at the limit leaves no time for a backoff.
        assert(gate.afterScan(CadScan::Busy, due + cadWaitTimeoutMs, 740));
        assert(!gate.deferred(due + cadWaitTimeoutMs));
    }
}

static void checkWrap()
{
    CadGate gate;
    const uint32_t start = UINT32_MAX - 100;
    assert(gate.beforeScan(start) == CadStep::Scan);
    assert(!gate.afterScan(CadScan::Busy, start, 300));
    assert(gate.deferred(start + 299u) && !gate.deferred(start + 300u));
    // A deadline can land exactly on zero.
    CadGate zero;
    assert(zero.beforeScan(UINT32_MAX - 199) == CadStep::Scan);
    assert(!zero.afterScan(CadScan::Busy, UINT32_MAX - 199, 200));
    assert(zero.deferred(UINT32_MAX) && !zero.deferred(0));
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

// The end must come after the frame, and not much later: until then nobody notices
// that the chip has lost its supply.
static void checkTxLimit()
{
    // Against the formulas of the data sheets.
    for (int sf = 5; sf <= 12; sf++)
        for (const float khz : {7.8f, 41.7f, 62.5f, 125.0f, 250.0f, 500.0f, 1625.0f})
            for (int cr = 5; cr <= 8; cr++)
                for (const int preamble : {6, 8, 255})
                    for (int bytes = 1; bytes <= 255; bytes++)
                    {
                        const double symbolMs = (1 << sf) / khz;
                        const bool low = sf < 7;
                        const double bits = 8 * bytes - 4 * sf + (low ? 0 : 8) + 16 + 20;
                        const auto onAir = [&](bool optimized) {
                            const double blocks = std::ceil(std::max(bits, 0.0) / (4 * (optimized ? sf - 2 : sf)));
                            return (preamble + (low ? 6.25 : 4.25) + 8 + blocks * cr) * symbolMs;
                        };
                        // An SX128x optimizes from SF11 on, the others from 16 ms.
                        const double longest = std::max(onAir(symbolMs >= 16), onAir(sf > 10));
                        const float computed = loraOnAirMs(bytes, sf, khz, cr, preamble);
                        assert(computed >= longest * 0.99999 && computed <= longest + 10.01 * symbolMs);
                    }
    // Measured from SetTx to the end on a T-Beam 1W at 125 kHz and 4/5: spreading
    // factor, bytes, ms.
    for (const auto &[sf, bytes, ms] : {std::tuple{12, 48, 2311.2f}, {12, 148, 5587.8f}, {7, 48, 107.3f},
                                        {7, 88, 162.8f}, {7, 228, 368.0f}})
    {
        const float onAir = loraOnAirMs(bytes, sf, 125, 5, 8);
        assert(ms - onAir > 8 && ms - onAir < 11);
        assert(txLimitMs(onAir) > ms + 90 && txLimitMs(onAir) < ms * 1.03f + 101);
    }
    // The longest frame of all takes minutes.
    static_assert(txLimitMs(loraOnAirMs(255, 12, 7.8f, 8, 255)) > 360000);

    // Sync word of 8 bytes and CRC, at the slowest rate of an SX126x.
    static_assert(fskOnAirMs(255, 0.6f, 32, false) > 8 * (255 + 8 + 2) / 0.6f + 32 / 0.6f);
    static_assert(txLimitMs(fskOnAirMs(255, 9.6f, 32, false)) == 336);
    static_assert(fskOnAirMs(100, 1.2f, 32, true) == 2 * fskOnAirMs(100, 1.2f, 32, false));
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

static void checkRxAirtime()
{
    // The header field of 1 to 4 is 4/5 to 4/8, anything else is not known.
    static_assert(headerCodingRate(0) == 0 && headerCodingRate(1) == 5 && headerCodingRate(4) == 8);
    static_assert(headerCodingRate(5) == 0 && headerCodingRate(7) == 0 && headerCodingRate(255) == 0);
    // As the Semtech calculator: 41.216 ms and 3809.28 ms.
    assert(rxAirtimeMs(10, 7, 125, 5, 8) == 41);
    assert(rxAirtimeMs(60, 12, 125, 8, 8) == 3809);
    // Exact, unlike the limit for a transmit: low data rate optimization only from a
    // symbol of 16 ms on, as the chips are set, and 8 bits less at SF5 and SF6.
    assert(rxAirtimeMs(60, 11, 250, 5, 8) == 616 && rxAirtimeMs(60, 12, 500, 5, 8) == 575);
    assert(rxAirtimeMs(60, 11, 125, 5, 8) == 1479 && rxAirtimeMs(60, 6, 125, 5, 8) == 65);
    // Nothing is guessed.
    assert(rxAirtimeMs(60, 12, 125, 0, 8) == 0);
    assert(rxAirtimeMs(0, 12, 125, 8, 8) == 0 && rxAirtimeMs(-1, 12, 125, 8, 8) == 0);
    assert(rxAirtimeMs(60, 0, 125, 8, 8) == 0 && rxAirtimeMs(60, 12, 0, 8, 8) == 0);
}

int main()
{
    checkRxAirtime();
    checkTxLimit();
    checkFskPreamble();
    checkScanLimit();
    checkFreeAndFailedScans();
    checkBusyBackoffAndGiveUp();
    checkBackoffAtDeadline();
    checkWrap();
    checkDeadlines();
    puts("Radio policy passed");
    return 0;
}
