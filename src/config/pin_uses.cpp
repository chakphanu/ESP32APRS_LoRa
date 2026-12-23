#include "config/pin_uses.h"

#include "config.h"
#include "config/second_radio.h"
#include "config/wiring.h"
#include "settings/groups.h"
#include "settings/pins.h"
#include <cstring>

namespace fw::settings {
namespace {

using board::PinMask;
using board::pinMask;
using board::profile;

constexpr PinMask partsOf(const board::Profile &board)
{
    return board.taken | board.notSerial |
           pinMask(board.battery.pin, board.battery.gate, board.fan.pwm, board.fan.ntc, board.leds.tx, board.leds.rx, board.pixels.pin) |
           pinMask(board.panel.cs, board.panel.reset, board.panel.dc, board.panel.sclk, board.panel.mosi, board.panel.light) |
           pinMask(board.sd.cs, board.sd.detect, board.encoder.a, board.encoder.b, board.encoder.button) |
           pinMask(board.pmu.irq, board.pmuReset, board.radioEnable);
}
constexpr PinMask boardPins = partsOf(profile) | (profile.header ? ~profile.header : 0);
static_assert(!(partsOf(profile) & profile.header), "a part of the board on a free pin of its headers");

bool inUse(const LiveGroup &in, const Configuration &config, const void *draft)
{
    // The bus of the first radio is that of both.
    const RadioConfig *const second = secondRadio(config);
    if (&in.group == &radioPinsGroup)
        return config.rf.en || (second && second->en);
    if (second && &in.group == &radio2PinsGroup)
        return second->en;
    if (&in.group == &powerGroup)
        return true; // The start switches this pin also without the power saving.
    const unsigned enable = find(in.group, "enable");
    return enable == in.group.count || numberOf(in.group.fields[enable], draft) != 0;
}

// Calls found(in, row, index, pin) for each pin of the settings that are in use.
template <typename Found> void eachPin(const Configuration &config, Found found)
{
    for (const LiveGroup &in : liveGroups())
    {
        const Group &group = in.group;
        unsigned first = 0;
        while (first < group.count && !(group.fields[first].traits & Pin))
            ++first;
        for (unsigned row = 0; first < group.count && row < (in.rows ? in.rows : 1); ++row)
        {
            alignas(8) uint8_t draft[maxDraft];
            readLive(group, reinterpret_cast<const char *>(&config) + in.offset + row * in.rowSize, draft, row);
            if (!inUse(in, config, draft))
                continue;
            for (unsigned i = first; i < group.count; ++i)
                if (group.fields[i].traits & Pin)
                    found(in, row, i, static_cast<int>(numberOf(group.fields[i], draft)));
        }
    }
}

} // namespace

PinUser otherPinUser(const Configuration &config, const LiveGroup &in, unsigned row, unsigned index, const void *draft)
{
    const Group &group = in.group;
    const int pin = group.fields[index].traits & Pin ? static_cast<int>(numberOf(group.fields[index], draft)) : -1;
    if (pin < 0 || !inUse(in, config, draft))
        return {};
    for (unsigned i = 0; i < group.count; ++i)
        if (i != index && group.fields[i].traits & Pin && numberOf(group.fields[i], draft) == pin)
            return {in.key, static_cast<uint8_t>(row)};
    PinUser user;
    eachPin(config, [&](const LiveGroup &other, unsigned otherRow, unsigned, int used) {
        if (used == pin && !user.group && !(&other == &in && otherRow == row))
            user = {other.key, static_cast<uint8_t>(otherRow)};
    });
    if (user.group || !(boardPins >> pin & 1))
        return user;
    // The parts that have settings are on pins of the board, too. A radio has more pins than
    // the profile names.
    if (&group == &radioPinsGroup && profile.wired & board::Wired::Radio)
        return {};
    for (const WiredPin &wired : wiredPins)
        if (wired.value == pin && isWired(in, index, row))
            return {};
    return {"board"};
}

PinMask freePins(const Configuration &config)
{
    PinMask free = profile.header & usablePins & ~foundMemoryPins & ~startPins;
    eachPin(config, [&](const LiveGroup &, unsigned, unsigned, int pin) {
        if (pin >= 0)
            free &= ~pinMask(pin);
    });
    return free;
}

} // namespace fw::settings
