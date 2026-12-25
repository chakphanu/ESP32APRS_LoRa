// The outputs of the AXP152 against its data sheet: REG 12H has one bit for each output, and
// REG 15H the switch, the voltage and the current limit of LDO0.
#include <Arduino.h>
#include <cstring>
#include <XPowersAXP152.tpp>
#undef NDEBUG
#include <cassert>
#include <initializer_list>

static uint8_t registers[256];
static bool broken = false;
static int readBytes(uint8_t, uint8_t reg, uint8_t *data, uint8_t length)
{
    if (broken)
        return -1;
    memcpy(data, registers + reg, length);
    return 0;
}
static int writeBytes(uint8_t, uint8_t reg, uint8_t *data, uint8_t length)
{
    if (broken)
        return -1;
    memcpy(registers + reg, data, length);
    return 0;
}

struct Output
{
    bool (XPowersAXP152::*on)(), (XPowersAXP152::*off)(), (XPowersAXP152::*isOn)();
    uint8_t reg, bit;
};
#define OUTPUT_OF(name, reg, bit) \
    {&XPowersAXP152::enable##name, &XPowersAXP152::disable##name, &XPowersAXP152::isEnable##name, reg, bit}
constexpr Output outputs[] = {OUTPUT_OF(DC3, 0x12, 5),   OUTPUT_OF(DC4, 0x12, 4),   OUTPUT_OF(ALDO1, 0x12, 3),
                              OUTPUT_OF(ALDO2, 0x12, 2), OUTPUT_OF(DLDO1, 0x12, 1), OUTPUT_OF(DLDO2, 0x12, 0),
                              OUTPUT_OF(LDO0, 0x15, 7)};

int main()
{
    XPowersAXP152 pmu;
    registers[XPOWERS_AXP152_IC_TYPE] = XPOWERS_AXP152_CHIP_ID;
    assert(pmu.begin(AXP152_SLAVE_ADDRESS, readBytes, writeBytes));

    // Each output changes its own bit and no other.
    for (const Output &output : outputs)
    {
        const uint8_t mask = 1u << output.bit;
        registers[output.reg] = 0;
        assert(!(pmu.*output.isOn)() && (pmu.*output.on)() && registers[output.reg] == mask && (pmu.*output.isOn)());
        registers[output.reg] = 0xff;
        assert((pmu.*output.off)() && registers[output.reg] == uint8_t(~mask) && !(pmu.*output.isOn)());
    }

    constexpr struct { uint16_t millivolts; uint8_t code; } voltages[] = {
        {5000, 0x00}, {3300, 0x10}, {2800, 0x20}, {2500, 0x30}};
    for (const auto &voltage : voltages)
        for (const uint8_t others : {0x00, 0xcf}) // The switch and the current limit stay.
        {
            registers[0x15] = others | (0x30 & ~voltage.code);
            assert(pmu.setLDO0Voltage(voltage.millivolts) && registers[0x15] == (others | voltage.code));
            assert(pmu.getLDO0Voltage() == voltage.millivolts);
        }
    for (const uint16_t wrong : {0, 1800, 3000, 5100})
        assert(!pmu.setLDO0Voltage(wrong) && registers[0x15] == 0xff);
    broken = true;
    assert(!pmu.setLDO0Voltage(5000) && !pmu.getLDO0Voltage());
    puts("AXP152: outputs passed");
}
