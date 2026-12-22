#include "board/pmu_rails.h"
#include "board/display_supply.h"
#include "board/i2c_recovery.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/radio_supply.h"

namespace fw::board {

#if FW_BOARD_HAS_AXP2101
namespace {

using Pmu = decltype(PMU);

// Only what a sleep has to tell apart.
enum class Role : uint8_t { Other, Radio, Gnss, Panel };

struct Rail
{
    Role role;
    bool (Pmu::*setVoltage)(uint16_t);
    bool (Pmu::*enable)();
    bool (Pmu::*disable)();
};

#define PMU_RAIL(role, name) {Role::role, &Pmu::set##name##Voltage, &Pmu::enable##name, &Pmu::disable##name}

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
    PMU_RAIL(Other, DC5),   // Pin header, like the next three
    PMU_RAIL(Other, ALDO1),
    PMU_RAIL(Other, ALDO3),
    PMU_RAIL(Other, BLDO2),
    PMU_RAIL(Other, ALDO2), // SD card
    PMU_RAIL(Gnss, ALDO4),
    PMU_RAIL(Other, DC3),   // Pin header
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

} // namespace

void setUpPmuRails()
{
    for (const Rail &rail : rails)
        (PMU.*rail.setVoltage)(railMillivolts);
    for (const Rail &rail : rails)
        (PMU.*rail.enable)();
}

bool cutPmuRails(KeptRails kept, bool toTheEnd)
{
    const bus::I2cVendorLease lease(pmuDevice(), 0);
    if (!lease)
        return false;
    bool success = true;
    for (const Rail &rail : rails)
    {
        if ((rail.role == Role::Radio && kept.radio) || (rail.role == Role::Gnss && kept.gnss))
            continue;
        const bool disabled = (PMU.*rail.disable)();
        // A failed write may still have reached the chip.
        if (rail.role == Role::Panel)
            noteDisplayRailOff();
        if (!disabled)
        {
            success = false;
            if (!toTheEnd)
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
        if (!(PMU.*rails[nextRail].enable)())
            return false;
    return true;
}
#else
void setUpPmuRails() {}
bool cutPmuRails(KeptRails, bool) { return true; }
bool restorePmuRails(uint8_t &) { return true; }
#endif

} // namespace fw::board
