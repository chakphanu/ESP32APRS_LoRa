#include "board/pmu_rails.h"
#include <Arduino.h>
#include "board/display_supply.h"
#include "board/i2c_recovery.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/profile.h"
#include "board/radio_supply.h"

namespace fw::board {

#if FW_HAS_AXP2101
namespace {

using Pmu = decltype(PMU);

// Only what a sleep has to tell apart.
enum class Role : uint8_t {
    Other,
    Radio,
    Gnss,
    Panel,
    Header // Off in a deep sleep only: nobody knows what hangs on it.
};

struct Rail
{
    const char *name;
    Role role;
    uint16_t (Pmu::*voltage)();
    bool (Pmu::*setVoltage)(uint16_t);
    bool (Pmu::*enable)();
    bool (Pmu::*disable)();
};

#define PMU_RAIL(role, name) \
    {#name, Role::role, &Pmu::get##name##Voltage, &Pmu::set##name##Voltage, &Pmu::enable##name, &Pmu::disable##name}

// From the schematics and the tables of LilyGO, in the order in which they are switched.
constexpr Rail rails[] = {
#if defined(T_BEAM_S3_SUPREME)
    PMU_RAIL(Other, DC5),   // M.2 socket
    PMU_RAIL(Panel, ALDO1), // and BME280, magnetometer
    PMU_RAIL(Radio, ALDO3),
    PMU_RAIL(Other, BLDO2), // Pin header
    PMU_RAIL(Other, ALDO2), // Sensors
    PMU_RAIL(Gnss, ALDO4),
    PMU_RAIL(Other, BLDO1), // SD card
    PMU_RAIL(Other, DC3),   // M.2 socket
#elif defined(T_BEAM_S3_BPF)
    // The radio has its supply from GPIO16. BLDO1 feeds nothing.
    // The other rails of the pin header have always gone off in every sleep.
    PMU_RAIL(Other, DC5),
    PMU_RAIL(Other, ALDO1),
    PMU_RAIL(Header, ALDO3),
    PMU_RAIL(Other, BLDO2),
    PMU_RAIL(Other, ALDO2), // SD card
    PMU_RAIL(Gnss, ALDO4),
    PMU_RAIL(Other, DC3),
#elif defined(TTGO_T_Beam_V1_2)
    PMU_RAIL(Other, DC5),   // Nothing, but it has always been on. So has DC3.
    PMU_RAIL(Gnss, ALDO3),
    PMU_RAIL(Radio, ALDO2),
    PMU_RAIL(Other, DC3),
#endif
};
#undef PMU_RAIL

constexpr uint8_t railCount = sizeof(rails) / sizeof(rails[0]);
constexpr uint16_t railMillivolts = 3300;

constexpr bool feeds(Role role)
{
    for (const Rail &rail : rails)
        if (rail.role == role)
            return true;
    return false;
}
static_assert(feeds(Role::Radio) == (radioSupply(-1) == RadioSupply::PmuRail), "See board/radio_supply.h");
static_assert(feeds(Role::Panel) == (displaySupply(-1) == DisplaySupply::PmuRail), "See board/display_supply.h");

// Bit i: rails[i] did not come on at the start, nor since. No wake waits for it.
uint32_t refusedRails = 0;
static_assert(sizeof(rails) / sizeof(rails[0]) <= 32);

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

bool cutPmuRails(KeptRails kept, bool deepSleep)
{
    const bus::I2cVendorLease lease(pmuDevice(), 0);
    if (!lease)
        return false;
    bool success = true;
    for (const Rail &rail : rails)
    {
        if ((rail.role == Role::Radio && kept.radio) || (rail.role == Role::Gnss && kept.gnss) ||
            (rail.role == Role::Header && !deepSleep))
            continue;
        const bool disabled = (PMU.*rail.disable)();
        // A failed write may still have reached the chip.
        if (rail.role == Role::Panel)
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
bool cutPmuRails(KeptRails, bool) { return true; }
bool restorePmuRails(uint8_t &) { return true; }
#endif

} // namespace fw::board
