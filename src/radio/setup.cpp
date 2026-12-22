#include "setup.h"
#include "main.h"
#include <LibAPRSesp.h>
#include <atomic>
#include <cstring>
#include <type_traits>

namespace fw::radio {
namespace {

// AT commands set one value after the other. Wait for the last one, but let the
// radio not stay behind a writer that never stops.
constexpr uint32_t quietMs = 300, longestMs = 1000;

struct Channel
{
    bool (*const setUp)(Configuration *);
    RadioConfig Configuration::*const stored;
    bool (*const busy)();
    // Written by the poll task under the settings lock.
    RadioConfig chip{}, seen{};
    bool known = false; // chip and seen hold something
    uint32_t changedMs = 0, sinceMs = 0;
    std::atomic<bool> changing{false}, waiting{true}, running{false};
};

bool rf1Busy() { return ax25_stateTx; }

Channel channels[] = {
    {APRS_init, &Configuration::rf, rf1Busy},
#ifdef RF2
    {APRS_init2, &Configuration::rf1, APRS_rf2TxBusy},
#endif
};

// What a setup reads, so that no other task writes it meanwhile. It has a fixed place
// because the transmit queue waits for the setup, which so cannot fail for want of
// heap. One is enough: the poll starts after startRadios() and sets up one radio
// after the other.
Configuration setupCopy;

// The generation of the values in Channel::seen.
std::atomic<uint32_t> looked{UINT32_MAX};

// A difference in the padding only costs one more setup.
static_assert(std::is_trivially_copyable<RadioConfig>::value, "Compared as bytes");
bool same(const RadioConfig &a, const RadioConfig &b) { return !std::memcmp(&a, &b, sizeof(a)); }

void look(uint32_t now)
{
    if (settings::generation() == looked)
        return;
    const settings::Read read; // Busy: the next pass looks again.
    if (!read)
        return;
    for (Channel &c : channels)
    {
        const RadioConfig &stored = config.*c.stored;
        if (same(c.seen, stored))
            continue;
        std::memcpy(&c.seen, &stored, sizeof(stored));
        c.waiting = true;
        if (!c.known)
            continue; // The first setup waits for nothing.
        c.changedMs = now;
        if (!c.changing)
            c.sinceMs = now;
        c.changing = true;
    }
    looked = settings::generation();
}

void setUp(Channel &c)
{
    if (c.busy())
        return;
    {
        const settings::Read read;
        // Under the lock no SameSettings can queue a frame.
        if (!read || settings::generation() != looked || c.busy())
            return;
        setupCopy = config;
        std::memcpy(&c.chip, &c.seen, sizeof(c.chip));
        c.known = true;
        // In this order for setupPending().
        c.running = true;
        c.waiting = c.changing.load();
    }
    c.setUp(&setupCopy); // APRS_radioStatus() tells how it went.
    c.sinceMs = millis();
    c.running = false;
}

} // namespace

void startRadios()
{
    look(millis());
    for (Channel &c : channels)
        setUp(c);
}

void followSettings()
{
    look(millis());
    for (Channel &c : channels)
    {
        if (!c.waiting)
            continue;
        const uint32_t now = millis();
        if (c.changing && now - c.changedMs >= quietMs)
        {
            c.changing = false;
            // Changed and changed back.
            c.waiting = !c.known || !same(c.seen, c.chip);
        }
        if (c.waiting && (!c.changing || now - c.sinceMs >= longestMs))
            setUp(c);
    }
}

bool setupPending(uint8_t channel)
{
    const Channel &c = channels[channel - 1];
    return settings::generation() != looked || c.waiting || c.running;
}

bool chipsFollow()
{
    for (const Channel &c : channels)
        if (!c.known || !same(c.chip, config.*c.stored))
            return false;
    return true;
}

SameSettings::SameSettings(uint8_t channel)
{
    const Channel &c = channels[channel - 1];
    same_ = read_ && c.known && !c.running && !c.changing && same(c.chip, config.*c.stored);
}

} // namespace fw::radio
