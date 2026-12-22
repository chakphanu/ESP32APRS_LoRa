// Which rails go on and off, what a fault of the bus at any access does, and that no rail
// ever comes on with a voltage that nobody has set.
#include "board/i2c_recovery.h"
#include "board/pmu.h"
#include "board/pmu_bus.h"
#include "board/pmu_rails.h"
#include <cstring>
#undef NDEBUG
#include <cassert>
#include <initializer_list>

XPowersAXP2101 PMU;
bool busFree = true;
unsigned errorLogs = 0;
static unsigned panelNotes = 0;
void fw::board::noteDisplayPowerOff() { ++panelNotes; }

// From the data sheet of the AXP2101: the switch and the voltage of each rail, and the code
// of 3300 mV.
struct RailBits { uint8_t reg, bit, voltage, code; };
enum { DC1, DC3, DC5, ALDO1, ALDO2, ALDO3, ALDO4, BLDO1, BLDO2, Count };
constexpr RailBits bits[Count] = {
    {0x80, 0, 0x82, 18}, {0x80, 2, 0x84, 105}, {0x80, 4, 0x86, 19}, {0x90, 0, 0x92, 28}, {0x90, 1, 0x93, 28},
    {0x90, 2, 0x94, 28}, {0x90, 3, 0x95, 28}, {0x90, 4, 0x96, 28}, {0x90, 5, 0x97, 28}};
constexpr unsigned bit(int rail) { return 1u << rail; }
#if defined(T_BEAM_S3_SUPREME)
constexpr unsigned used = 0x1ff & ~bit(DC1), radio = bit(ALDO3), gnss = bit(ALDO4), header = 0, panel = bit(ALDO1);
#elif defined(T_BEAM_S3_BPF)
constexpr unsigned used = 0x1ff & ~bit(DC1) & ~bit(BLDO1), radio = 0, gnss = bit(ALDO4), header = bit(ALDO3), panel = 0;
#else
constexpr unsigned used = bit(DC3) | bit(DC5) | bit(ALDO2) | bit(ALDO3), radio = bit(ALDO2), gnss = bit(ALDO3), header = 0,
                   panel = 0;
#endif

static uint8_t registers[256];
static long accesses, failAt; // 0: never
static bool arrives;          // The failed write has reached the chip.
static int refused = -1;      // The voltage of this rail cannot be written.
static int lost = -1;         // The same, but the driver believes that it was.

static bool voltageRight(int rail)
{
    return (registers[bits[rail].voltage] & (rail == DC3 ? 0x7f : 0x1f)) == bits[rail].code;
}
static bool isOn(int rail) { return registers[bits[rail].reg] >> bits[rail].bit & 1; }
static unsigned rails()
{
    unsigned on = 0;
    for (int rail = 0; rail < Count; ++rail)
        on |= isOn(rail) ? bit(rail) : 0;
    return on;
}
static int readBytes(uint8_t, uint8_t reg, uint8_t *data, uint8_t length)
{
    if (++accesses == failAt)
        return -1;
    memcpy(data, registers + reg, length);
    return 0;
}
static int writeBytes(uint8_t, uint8_t reg, uint8_t *data, uint8_t length)
{
    const bool fails = ++accesses == failAt;
    for (int rail = 0; rail < Count; ++rail)
        if (reg == bits[rail].voltage && (rail == refused || rail == lost))
            return rail == refused ? -1 : 0;
    const unsigned before = rails();
    if (!fails || arrives)
        memcpy(registers + reg, data, length);
    for (int rail = 0; rail < Count; ++rail)
        assert(!(rails() & ~before & bit(rail)) || voltageRight(rail));
    assert(isOn(DC1) && registers[bits[DC1].voltage] == bits[DC1].code); // It feeds the CPU.
    return fails ? -1 : 0;
}

// After power-on: every other rail has a low voltage.
static void powerOn(bool all)
{
    memset(registers, 0, sizeof registers);
    registers[3] = 0x4a;
    registers[0x80] = all ? 0x1f : 1;
    registers[0x90] = all ? 0xff : 0;
    for (const RailBits &rail : bits)
        registers[rail.voltage] = 5;
    registers[bits[DC1].voltage] = bits[DC1].code;
    accesses = failAt = 0;
    refused = lost = -1;
    errorLogs = panelNotes = 0;
}
static void checkSetUp(unsigned expected)
{
    assert((rails() & used) == expected);
    for (int rail = 1; rail < Count; ++rail)
        assert(!(expected & bit(rail)) || voltageRight(rail));
}
static bool wake(int attempts)
{
    uint8_t next = 0;
    while (!fw::board::restorePmuRails(next))
        if (--attempts == 0)
            return false;
    return true;
}

static void start()
{
    for (const bool all : {true, false})
    {
        powerOn(all);
        fw::board::setUpPmuRails();
        checkSetUp(used);
        assert(!errorLogs && (rails() & ~used) == (all ? 0x1ffu & ~used : bit(DC1))); // The others are left alone.
        const long total = accesses;
        // One fault anywhere is repaired.
        for (long at = 1; at <= total + 6; ++at)
            for (const bool reached : {false, true})
            {
                powerOn(all);
                failAt = at;
                arrives = reached;
                fw::board::setUpPmuRails();
                checkSetUp(used);
                assert(!errorLogs);
            }
        // One that lasts leaves that rail as it is and the others work.
        for (int rail = 1; rail < Count; ++rail)
            for (int *broken : {&refused, &lost})
            {
                if (!(used & bit(rail)))
                    continue;
                powerOn(all);
                *broken = rail;
                fw::board::setUpPmuRails();
                assert(errorLogs == 1 && registers[bits[rail].voltage] == 5 && isOn(rail) == all);
                assert((rails() & used) == (all ? used : used & ~bit(rail)));
                // After a sleep it stays off and holds up no other, until the chip takes the voltage.
                assert(fw::board::cutPmuRails({false, false}, true) && !(rails() & used));
                assert(wake(1) && (rails() & used) == (used & ~bit(rail)) && errorLogs == 2);
                *broken = -1;
                assert(wake(1));
                checkSetUp(used);
                // From now on it is a rail like the others: a fault is repeated.
                for (long at = 1; at < 70; ++at)
                {
                    failAt = 0;
                    assert(fw::board::cutPmuRails({false, false}, true));
                    accesses = 0;
                    failAt = at;
                    arrives = false;
                    assert(wake(2));
                    checkSetUp(used);
                }
                failAt = 0;
            }
    }
}

static void sleeps()
{
    struct { fw::board::KeptRails kept; bool deep; unsigned stays; } const modes[] = {
        {{true, true}, false, radio | gnss | header}, // A
        {{false, true}, false, gnss | header},        // A, no radio in use
        {{true, false}, false, radio | header},       // B
        {{false, false}, false, header},
        {{false, false}, true, 0}};                   // C
    for (const auto &mode : modes)
        for (long at = 0; at < 70; ++at)
            for (const bool reached : {false, true})
            {
                powerOn(false);
                fw::board::setUpPmuRails();
                accesses = 0;
                failAt = at;
                arrives = reached;
                const bool cut = fw::board::cutPmuRails(mode.kept, mode.deep);
                const bool failed = at && accesses >= at;
                assert(cut == !failed && (rails() & used & mode.stays) == mode.stays);
                const unsigned left = rails() & used & ~mode.stays;
                assert(!cut || !left);
                assert(!mode.deep || (left & (left - 1)) == 0); // One at most: the others get their attempt.
                assert(panelNotes == (cut || mode.deep ? unsigned(panel != 0) : panelNotes));
                assert(!panel || isOn(ALDO1) || panelNotes == 1); // Also after a write that failed.
                assert(wake(2)); // One fault costs one attempt at most.
                checkSetUp(used);
            }
    powerOn(false);
    fw::board::setUpPmuRails();
    busFree = false;
    assert(!fw::board::cutPmuRails({false, false}, true) && !wake(1) && (rails() & used) == used);
    busFree = true;
}

int main()
{
    PMU.begin(0x34, readBytes, writeBytes);
    start();
    sleeps();
}
