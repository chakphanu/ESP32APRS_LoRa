#include "board/pmu_rails.h"
#include <Arduino.h>
#include "board/i2c_recovery.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/profile.h"
#include <array>

namespace fw::board {

#if FW_HAS_AXP2101
namespace {

using Pmu = decltype(PMU);

struct Rail
{
    const char *name;
    RailUse use;
    uint16_t (Pmu::*voltage)();
    bool (Pmu::*setVoltage)(uint16_t);
    bool (Pmu::*enable)();
    bool (Pmu::*disable)();
};

constexpr Rail railOf(PmuRail wanted)
{
#define PMU_RAIL(name) \
    case PmuOutput::name: \
        return {#name, wanted.use, &Pmu::get##name##Voltage, &Pmu::set##name##Voltage, &Pmu::enable##name, &Pmu::disable##name}
    switch (wanted.output)
    {
        PMU_RAIL(DC3);
        PMU_RAIL(DC5);
        PMU_RAIL(ALDO1);
        PMU_RAIL(ALDO2);
        PMU_RAIL(ALDO3);
        PMU_RAIL(ALDO4);
        PMU_RAIL(BLDO1);
        PMU_RAIL(BLDO2);
    }
#undef PMU_RAIL
    return {};
}

constexpr uint8_t railCount = profile.railCount;
constexpr uint8_t outputCount = static_cast<uint8_t>(PmuOutput::BLDO2) + 1;
constexpr uint16_t railMillivolts = 3300;

// The rails of the profile, in its order, with the functions of the driver.
constexpr std::array<Rail, railCount> rails = [] {
    std::array<Rail, railCount> all{};
    for (uint8_t i = 0; i < railCount; ++i)
        all[i] = railOf(profile.rails[i]);
    return all;
}();

// Bit i: rails[i] did not come on at the start, nor since. No wake waits for it.
uint32_t refusedRails = 0;
static_assert(railCount <= 32);

void logRefusal([[maybe_unused]] const Rail &rail)
{
    log_e("The PMU refuses %s, the rail stays as it is", rail.name);
}

// Never with a voltage that nobody has set: the parts behind it are made for one.
bool switchOn(const Rail &rail)
{
    const auto right = [&] { return (PMU.*rail.voltage)() == railMillivolts; };
    if (!right() && (!(PMU.*rail.setVoltage)(railMillivolts) || !right()))
        return false;
    return (PMU.*rail.enable)();
}

} // namespace

void setUpPmuRails()
{
    refusedRails = 0;
    uint32_t bit = 1;
    for (const Rail &rail : rails)
    {
        bool on = false;
        for (int tries = 0; tries < 3 && !on; ++tries)
            on = switchOn(rail);
        if (!on)
        {
            refusedRails |= bit;
            logRefusal(rail);
        }
        bit <<= 1;
    }
}

template <uint8_t output>
void cutIfUnused()
{
    if constexpr (output < outputCount)
    {
        constexpr bool used = [] {
            for (uint8_t i = 0; i < railCount; ++i)
                if (profile.rails[i].output == static_cast<PmuOutput>(output))
                    return true;
            return false;
        }();
        if constexpr (!used)
        {
            constexpr Rail rail = railOf({static_cast<PmuOutput>(output)});
            (PMU.*rail.disable)();
        }
        cutIfUnused<output + 1>();
    }
}

void cutUnusedPmuRails() { cutIfUnused<0>(); }

bool cutPmuRails(KeptRails kept, bool deepSleep)
{
    const bus::I2cVendorLease lease(pmuDevice(), 0);
    if (!lease)
        return false;
    bool success = true;
    for (const Rail &rail : rails)
    {
        if ((rail.use == RailUse::Radio && kept.radio) || (rail.use == RailUse::Gnss && kept.gnss) ||
            (rail.use == RailUse::Header && !deepSleep))
            continue;
        const bool disabled = (PMU.*rail.disable)();
        // A failed write may still have reached the chip.
        if (rail.use == RailUse::Panel)
            noteDisplayPowerOff();
        if (!disabled)
        {
            success = false;
            if (!deepSleep)
                break;
        }
    }
    return success;
}

bool restorePmuRails(uint8_t &nextRail)
{
    if (nextRail == railCount)
        return true;
    const bus::I2cVendorLease lease(pmuDevice(), 0);
    if (!lease)
        return false;
    for (; nextRail < railCount; ++nextRail)
    {
        const uint32_t bit = 1u << nextRail;
        if (switchOn(rails[nextRail]))
            refusedRails &= ~bit;
        else if (refusedRails & bit)
            logRefusal(rails[nextRail]);
        else
            return false;
    }
    return true;
}
#else
void setUpPmuRails() {}
void cutUnusedPmuRails() {}
bool cutPmuRails(KeptRails, bool) { return true; }
bool restorePmuRails(uint8_t &) { return true; }
#endif

} // namespace fw::board
