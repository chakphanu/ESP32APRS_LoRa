// Runs the real RadioLib and the real driver on a simulated chip and compares
// what begin() accepts with the limits on the radio page.
#include "../../lib/LibAPRS_LoRa/RadioHal.hpp"
#include "config.h"
#include "settings/groups.h"
#include <cassert>
#include <memory>
#include <vector>

using namespace fw::settings;

unsigned long clockUs = 0;
SPIClass SPI;
bool IRadioHal::fifoGet(volatile uint8_t *, int, volatile int *) { return false; }

// A chip that keeps its registers and its packet type.
static struct
{
    uint8_t type;
    std::vector<uint8_t> memory = std::vector<uint8_t>(65536);
    std::vector<uint8_t> sent;
    uint8_t packetType = 0;
} chip;

static bool isSx127x() { return chip.type >= RF_SX1272 && chip.type <= RF_SX1279; }
static bool isSx128x() { return chip.type >= RF_SX1280; }

void digitalWrite(int pin, int level)
{
    if (pin == 1 && level == LOW)
        chip.sent.clear();
}

uint8_t SPIClass::transfer(uint8_t value)
{
    auto &sent = chip.sent;
    sent.push_back(value);
    const size_t at = sent.size() - 1;
    if (isSx127x())
    {
        if (!at)
            return 0;
        uint8_t &reg = chip.memory[(sent[0] & 0x7f) + at - 1];
        if (sent[0] & 0x80)
            reg = value;
        return reg;
    }
    const bool newer = isSx128x();
    const uint8_t command = sent[0];
    const size_t address = at < 2 ? 0 : sent[1] << 8 | sent[2 < at ? 2 : at];
    if (command == 0x8a && at == 1)
        chip.packetType = value;
    if (command == (newer ? 0x03 : 0x11) && at >= 2)
        return chip.packetType;
    if (command == 0x17 && at >= 2)
        return 0; // no device errors
    if (command == (newer ? 0x18 : 0x0d) && at >= 3)
        chip.memory[address + at - 3] = value;
    if (command == (newer ? 0x19 : 0x1d) && at >= 4)
        return chip.memory[address + at - 4];
    return 0x22; // the status: ready
}

template <typename T> static std::unique_ptr<IRadioHal> make() { return std::make_unique<RadioHal<T>>(SPI, 1, 2, 3, 4); }

static std::unique_ptr<IRadioHal> makeHal(uint8_t type)
{
    switch (type)
    {
    case RF_SX1262: return make<SX1262>();
    case RF_SX1272: return make<SX1272>();
    case RF_SX1273: return make<SX1273>();
    case RF_SX1276: return make<SX1276>();
    case RF_SX1278: return make<SX1278>();
    case RF_SX1279: return make<SX1279>();
    case RF_SX1280: return make<SX1280>();
    case RF_SX1281: return make<SX1281>();
    case RF_SX1282: return make<SX1282>();
    default: return make<SX1268>();
    }
}

// The calls of initRadio() that can refuse a setting.
static bool chipTakes(const RadioConfig &radio)
{
    chip.type = radio.type;
    std::fill(chip.memory.begin(), chip.memory.end(), 0);
    if (isSx127x())
        chip.memory[0x42] = radio.type >= RF_SX1276 ? 0x12 : 0x22;
    else
        std::memcpy(&chip.memory[0x0320], radio.type == RF_SX1262 ? "SX1261" : "SX1268", 6);
    const auto hal = makeHal(radio.type);
    const float freq = radio.freq + (radio.freq_offset / 1000000.0);
    if (radio.mode == RF_MODE_LoRa)
        return hal->begin(freq, radio.bw, radio.sf, radio.cr, radio.sync, radio.power, radio.preamble, 1,
                          RF_TCXO_VOLTAGE) == RADIOLIB_ERR_NONE;
    return hal->beginFSK(freq, radio.br, radio.br * 0.25f, radio.bw, radio.power, radio.preamble, false,
                         RF_TCXO_VOLTAGE) == RADIOLIB_ERR_NONE &&
           hal->setDataShaping(radio.shaping) == RADIOLIB_ERR_NONE && hal->setEncoding(radio.encoding) == RADIOLIB_ERR_NONE;
}

static bool tableTakes(const RadioConfig &radio)
{
    for (unsigned i = 0; i < radioGroup.count; ++i)
        if (check(radioGroup, i, &radio) != Issue::None)
            return false;
    return true;
}

static unsigned compared = 0;
static void compare(const RadioConfig &radio, const char *what, double value, bool stricter = false)
{
    ++compared;
    const bool wanted = chipTakes(radio), shown = tableTakes(radio);
    if (wanted == shown || (stricter && !shown))
        return;
    std::printf("chip %d mode %d %s %g: the chip %s it, the table does not agree\n", radio.type, radio.mode, what,
                value, wanted ? "takes" : "refuses");
    std::exit(1);
}

static RadioConfig working(uint8_t type, uint8_t mode)
{
    RadioConfig radio{};
    radio.type = type;
    radio.mode = mode;
    const bool sx127x = type >= RF_SX1272 && type <= RF_SX1279, sx128x = type >= RF_SX1280;
    radio.freq = sx128x ? 2450 : type == RF_SX1272 || type == RF_SX1273 ? 868 : 433.775F;
    radio.bw = mode != RF_MODE_LoRa ? (sx127x ? 15.6F : 14.6F) : sx128x ? 812.5F : 125;
    radio.br = 9.6F;
    radio.sf = 9;
    radio.cr = 5;
    radio.sync = 0x12;
    radio.power = 10;
    radio.max_power = 22;
    radio.preamble = 8;
    radio.shaping = 2;
    return radio;
}

int main()
{
    const Options types = limitsOf(radioGroup, find(radioGroup, "chip"), std::make_unique<RadioConfig>().get()).options;
    assert(types.count == 11);
    for (unsigned t = 0; t < types.count; ++t)
        for (uint8_t mode = RF_MODE_LoRa; mode <= RF_MODE_GFSK; ++mode)
        {
            const auto type = static_cast<uint8_t>(types.items[t].value);
            const RadioConfig good = working(type, mode);
            // The driver has no FSK receiver for an SX128x, whatever its begin() says.
            if (type >= RF_SX1280 && mode != RF_MODE_LoRa)
            {
                assert(check(radioGroup, find(radioGroup, "mode"), &good) == Issue::NotAnOption);
                continue;
            }
            assert(chipTakes(good) && tableTakes(good));
            RadioConfig radio = good;
            for (int power = -30; power <= 40; ++power)
            {
                radio.power = power;
                // Taken by some chips, but the driver then sends 20 dBm.
                if (type >= RF_SX1272 && type <= RF_SX1279 && (power == 18 || power == 19))
                    assert(!tableTakes(radio));
                else
                    compare(radio, "power", power);
            }
            radio = good;
            for (float freq = 100; freq <= 2600; freq += 2.5F)
                radio.freq = freq, compare(radio, "freq", freq);
            for (float freq : {149.999F, 409.999F, 525.001F, 810.001F, 960.001F, 1020.001F, 2400.0F, 137.0F, 860.0F})
                radio.freq = freq, compare(radio, "freq", freq);
            for (float freq : {137.0F, 150.0F, 410.0F, 525.0F, 810.0F, 860.0F, 960.0F, 1020.0F, 2400.0F, 2500.0F})
                for (int offset : {-500000, 500000})
                    radio.freq = freq, radio.freq_offset = offset, compare(radio, "freq with offset", freq);
            radio = good;
            // For some chips the library also takes values between two widths
            // and sets another one. The table has only real widths.
            const bool stricter = mode == RF_MODE_LoRa ? type <= RF_SX1268 : type >= RF_SX1272;
            for (int width = 0; width <= 20000; ++width)
                radio.bw = width / 10.0F, compare(radio, "bandwidth", radio.bw, stricter);
            for (float width : {31.25F, 203.125F, 406.25F, 812.5F, 1625.0F})
                radio.bw = width, compare(radio, "bandwidth", width, stricter);
            radio = good;
            for (int length = 0; length <= 255; ++length)
                radio.preamble = length, compare(radio, "preamble", length);
            radio = good;
            for (int sf = 0; sf <= 20; ++sf)
                radio.sf = sf, compare(radio, "sf", sf);
            radio = good;
            for (int cr = 0; cr <= 20; ++cr)
                radio.cr = cr, compare(radio, "cr", cr);
            radio = good;
            for (int rate = 1; rate <= 4000; ++rate)
                radio.br = rate / 10.0F, compare(radio, "bitrate", radio.br);
            radio = good;
            for (int shaping = 0; shaping <= 6; ++shaping)
                radio.shaping = shaping, compare(radio, "shaping", shaping);
            radio = good;
            for (int encoding = 0; encoding <= 5; ++encoding)
            {
                radio.encoding = encoding;
                // setEncoding() of an SX126x only turns whitening on and off.
                if (type <= RF_SX1268 && encoding && encoding != 2)
                    assert(tableTakes(radio) == (mode == RF_MODE_LoRa));
                else
                    compare(radio, "encoding", encoding);
            }
        }
    std::printf("Radio limits equal RadioLib in %u settings\n", compared);
}
