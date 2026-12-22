#include "setup.h"
#include "main.h"
#include "board/radio_drive.h"
#include "settings/groups.h"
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
    const uint8_t number;
    // Written by the poll task under the settings lock.
    RadioConfig chip{}, seen{};
    RadioConfig used{}; // The last ones with the radio on. Off until there are some.
    bool known = false; // chip and seen hold something
    uint32_t changedMs = 0, sinceMs = 0;
    std::atomic<bool> misfit{false}; // Only while waiting. Reported once.
    std::atomic<const char *> unfit{nullptr};
    std::atomic<bool> changing{false}, waiting{true}, running{false};
};

Channel channels[] = {
    {APRS_init, &Configuration::rf, 1},
#ifdef RF2
    {APRS_init2, &Configuration::rf1, 2},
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

// The first setting of the radio that does not fit the others, except those that a radio
// with the settings working has as well.
const char *findUnfit(const RadioConfig &radio, const RadioConfig *working)
{
    using namespace settings;
    for (unsigned i = 0; radio.en && i < radioGroup.count; ++i)
        if (check(radioGroup, i, &radio) != Issue::None && (!working || check(radioGroup, i, working) == Issue::None))
            return radioGroup.fields[i].key;
    return nullptr;
}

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
        c.unfit = findUnfit(c.seen, nullptr);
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

// AT sets the chip and the mode before the values that go with them. RadioLib refuses most
// of such a mix, but takes some with another bandwidth or encoding. The chip keeps its old
// settings and sends nothing until the new ones fit. What it had before counts as good:
// older firmware took more, and such a station must go on.
bool fits(Channel &c)
{
    const char *const unfit = findUnfit(c.seen, c.used.en ? &c.used : nullptr);
    if (unfit)
    {
        if (!c.misfit)
            log_e("RF%u waits: %s does not fit the other settings", c.number, unfit);
        c.unfit = unfit;
    }
    c.misfit = unfit != nullptr;
    return !unfit;
}

void setUp(Channel &c)
{
    if (APRS_txUnderWay(c.number))
        return;
    {
        const settings::Read read;
        // Under the lock no SameSettings can queue a frame.
        if (!read || settings::generation() != looked || APRS_txUnderWay(c.number))
            return;
        setupCopy = config;
        // The last place before the chip, whoever has written the power.
        int8_t &power = (setupCopy.*c.stored).power;
        power = board::safeDrive(c.number, power);
        std::memcpy(&c.chip, &c.seen, sizeof(c.chip));
        if (c.chip.en)
            c.used = c.chip;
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
    {
        if (const char *const unfit = c.unfit)
            log_e("RF%u: %s does not fit the other settings", c.number, unfit);
        setUp(c);
    }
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
            if (!c.waiting)
                c.misfit = false;
        }
        if (c.waiting && (!c.changing || now - c.sinceMs >= longestMs) && fits(c))
            setUp(c);
    }
}

bool setupPending(uint8_t channel)
{
    const Channel &c = channels[channel - 1];
    return settings::generation() != looked || c.waiting || c.running;
}

bool setupHeld(uint8_t channel) { return channels[channel - 1].misfit; }
const char *unfitSetting(uint8_t channel) { return channels[channel - 1].unfit; }

bool chipsFollow()
{
    for (const Channel &c : channels)
    {
        const RadioConfig &stored = config.*c.stored;
        // Of a power that is too high the chip has only a part.
        if (!c.known || !same(c.chip, stored) || stored.power != board::safeDrive(c.number, stored.power))
            return false;
    }
    return true;
}

SameSettings::SameSettings(uint8_t channel)
{
    const Channel &c = channels[channel - 1];
    same_ = read_ && c.known && !c.running && !c.changing && same(c.chip, config.*c.stored);
}

} // namespace fw::radio
