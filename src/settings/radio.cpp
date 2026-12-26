#include "settings/groups.h"
#include "core/features.h"
#include "config.h"
#include "board/radio_drive.h"
#include <algorithm>

namespace fw::settings {
namespace {

// The order on the page. A field that the radio does not use has no row.
enum Id : uint8_t
{
    Enable, Chip, Mode, Freq, FreqOffset, Power, PaGain, MaxPower, LnaGain, RxBoost, Bandwidth, Preamble,
    Sf, Cr, Sync, Ax25, Truncate, Cad, Bitrate, Shaping, Encoding, FieldCount
};

constexpr Field fields[] = {
    {"enable", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(RadioConfig, en)},
    {"chip", nullptr, Kind::Number, 0, 255, Whole | Drives, SETTINGS_MEMBER(RadioConfig, type)},
    {"mode", nullptr, Kind::Number, 0, 255, Whole | Drives, SETTINGS_MEMBER(RadioConfig, mode)},
    {"freq", "MHz", Kind::Number, 0, 2500, 0, SETTINGS_MEMBER(RadioConfig, freq)},
    {"freq_offset", "Hz", Kind::Number, -RF_FREQ_OFFSET_MAX, RF_FREQ_OFFSET_MAX, Whole | Drives | Advanced,
     SETTINGS_MEMBER(RadioConfig, freq_offset)},
    {"power", "dBm", Kind::Number, -128, 127, Whole, SETTINGS_MEMBER(RadioConfig, power)},
    {"pa_gain", "dB", Kind::Number, 0, 30, Whole | Drives | Advanced, SETTINGS_MEMBER(RadioConfig, pa)},
    {"max_power", "dBm", Kind::Number, 1, 60, Whole | Advanced, SETTINGS_MEMBER(RadioConfig, max_power)},
    {"lna_gain", "dB", Kind::Number, 0, 30, Whole | Advanced, SETTINGS_MEMBER(RadioConfig, lna_ext)},
    {"rx_boost", nullptr, Kind::Flag, 0, 1, Whole | Advanced, SETTINGS_MEMBER(RadioConfig, rx_boost)},
    {"bandwidth", "kHz", Kind::Number, 0, 2000, 0, SETTINGS_MEMBER(RadioConfig, bw)},
    {"preamble", nullptr, Kind::Number, 0, 255, Whole | Advanced, SETTINGS_MEMBER(RadioConfig, preamble)},
    {"sf", nullptr, Kind::Number, 5, 12, Whole, SETTINGS_MEMBER(RadioConfig, sf)},
    {"cr", nullptr, Kind::Number, 5, 8, Whole, SETTINGS_MEMBER(RadioConfig, cr)},
    {"sync", nullptr, Kind::Number, 0, 255, Whole | Advanced | Hex, SETTINGS_MEMBER(RadioConfig, sync)},
    {"ax25", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(RadioConfig, ax25)},
    {"truncate", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(RadioConfig, truncate)},
    {"cad", nullptr, Kind::Flag, 0, 1, Whole, SETTINGS_MEMBER(RadioConfig, cad)},
    {"bitrate", "kbps", Kind::Number, 0, 2000, 0, SETTINGS_MEMBER(RadioConfig, br)},
    {"shaping", nullptr, Kind::Number, 0, 255, Whole | Advanced, SETTINGS_MEMBER(RadioConfig, shaping)},
    {"encoding", nullptr, Kind::Number, 0, 255, Whole | Advanced, SETTINGS_MEMBER(RadioConfig, encoding)},
};
static_assert(sizeof(fields) / sizeof(fields[0]) == FieldCount && FieldCount <= maxFields);
static_assert(sizeof(RadioConfig) <= maxDraft);

// What begin() of each chip in lib/RadioLib accepts. tests/radio_limits runs
// the library against these tables, so an update of it cannot go unseen.
enum class Family : uint8_t { Sx126x, Sx1272, Sx1276, Sx128x };
struct ChipLimits
{
    uint8_t type;
    Family family;
    uint16_t freqMin, freqMax;
};
constexpr ChipLimits chips[] = {
    {RF_SX1261, Family::Sx126x, 410, 810}, // runs with the driver of the SX1268
    {RF_SX1262, Family::Sx126x, 150, 960},
    {RF_SX1268, Family::Sx126x, 410, 810},
    {RF_SX1272, Family::Sx1272, 860, 1020},
    {RF_SX1273, Family::Sx1272, 860, 1020},
    {RF_SX1276, Family::Sx1276, 137, 1020},
    {RF_SX1278, Family::Sx1276, 137, 525},
    {RF_SX1279, Family::Sx1276, 137, 960},
    {RF_SX1280, Family::Sx128x, 2400, 2500},
    {RF_SX1281, Family::Sx128x, 2400, 2500},
    {RF_SX1282, Family::Sx128x, 2400, 2500},
};

constexpr Option chipNames[] = {
    {RF_SX1261, "SX1261"}, {RF_SX1262, "SX1262"}, {RF_SX1268, "SX1268"}, {RF_SX1272, "SX1272"},
    {RF_SX1273, "SX1273"}, {RF_SX1276, "SX1276"}, {RF_SX1278, "SX1278"}, {RF_SX1279, "SX1279"},
    {RF_SX1280, "SX1280"}, {RF_SX1281, "SX1281"}, {RF_SX1282, "SX1282"}};
constexpr Option modes[] = {
    {RF_MODE_LoRa, "LoRa"}, {RF_MODE_G3RUH, "GFSK G3RUH"}, {RF_MODE_AIS, "AIS"}, {RF_MODE_GFSK, "(G)FSK"}};
constexpr Option shapings[] = {{0, "None"}, {1, "BT 0.3"}, {2, "BT 0.5"}, {4, "BT 1.0"}, {3, "BT 0.7"}};
constexpr Option encodings[] = {{0, "NRZ"}, {2, "Whitening"}, {1, "Manchester"}};

constexpr Option powers1272[] = {
    {2, nullptr}, {3, nullptr}, {4, nullptr}, {5, nullptr}, {6, nullptr}, {7, nullptr}, {8, nullptr}, {9, nullptr},
    {10, nullptr}, {11, nullptr}, {12, nullptr}, {13, nullptr}, {14, nullptr}, {15, nullptr}, {16, nullptr},
    {17, nullptr}, {18, nullptr}, {19, nullptr}, {20, nullptr}};
// These chips have nothing between 17 and 20 dBm.
constexpr Option powers1276[] = {
    {2, nullptr}, {3, nullptr}, {4, nullptr}, {5, nullptr}, {6, nullptr}, {7, nullptr}, {8, nullptr}, {9, nullptr},
    {10, nullptr}, {11, nullptr}, {12, nullptr}, {13, nullptr}, {14, nullptr}, {15, nullptr}, {16, nullptr},
    {17, nullptr}, {20, nullptr}};

constexpr Option loraWidths[] = {
    {7.8F, nullptr}, {10.4F, nullptr}, {15.6F, nullptr}, {20.8F, nullptr}, {31.25F, nullptr}, {41.7F, nullptr},
    {62.5F, nullptr}, {125, nullptr}, {250, nullptr}, {500, nullptr}};
constexpr Option loraWidths128x[] = {{203.125F, nullptr}, {406.25F, nullptr}, {812.5F, nullptr}, {1625, nullptr}};
// The receiver bandwidths of the FSK modes. RadioLib refuses 2.6 of an SX127x,
// because the float is a little below its limit.
constexpr Option fskWidths127x[] = {
    {3.1F, nullptr}, {3.9F, nullptr}, {5.2F, nullptr}, {6.3F, nullptr}, {7.8F, nullptr},
    {10.4F, nullptr}, {12.5F, nullptr}, {15.6F, nullptr}, {20.8F, nullptr}, {25, nullptr}, {31.3F, nullptr},
    {41.7F, nullptr}, {50, nullptr}, {62.5F, nullptr}, {83.3F, nullptr}, {100, nullptr}, {125, nullptr},
    {166.7F, nullptr}, {200, nullptr}, {250, nullptr}};
constexpr Option fskWidths126x[] = {
    {4.8F, nullptr}, {5.8F, nullptr}, {7.3F, nullptr}, {9.7F, nullptr}, {11.7F, nullptr}, {14.6F, nullptr},
    {19.5F, nullptr}, {23.4F, nullptr}, {29.3F, nullptr}, {39, nullptr}, {46.9F, nullptr}, {58.6F, nullptr},
    {78.2F, nullptr}, {93.8F, nullptr}, {117.3F, nullptr}, {156.2F, nullptr}, {187.2F, nullptr}, {234.3F, nullptr},
    {312, nullptr}, {373.6F, nullptr}, {467, nullptr}};

template <size_t N> constexpr Options all(const Option (&items)[N]) { return {items, N}; }
constexpr Options part(Options from, unsigned first, unsigned count)
{
    return {from.items + first, static_cast<uint8_t>(count)};
}

// The driver runs every other type as an SX1268.
const ChipLimits &limitsOfChip(uint8_t type)
{
    for (const ChipLimits &chip : chips)
        if (chip.type == type)
            return chip;
    return chips[2];
}

// The draft does not say which radio it is for.
constexpr int highestDrive()
{
    if (fw::feature::rf2 && board::radioDrive(1).highest != board::radioDrive(2).highest)
        return -1;
    return board::radioDrive(1).highest;
}
static_assert(highestDrive() >= 0, "Two radios with different limits need groups of their own");

void narrow(unsigned index, const void *draft, Limits &limits)
{
    const auto &radio = *static_cast<const RadioConfig *>(draft);
    const ChipLimits &chip = limitsOfChip(radio.type);
    const bool lora = radio.mode == RF_MODE_LoRa;
    const bool sx126x = chip.family == Family::Sx126x;
    const bool sx128x = chip.family == Family::Sx128x;
    const bool sx127x = !sx126x && !sx128x;

    switch (index)
    {
    case Chip: limits.options = all(chipNames); break;
    // The driver has no FSK receiver for the SX128x.
    case Mode: limits.options = sx128x ? part(all(modes), 0, 1) : all(modes); break;
    case Freq:
        // The chip gets the sum of both.
        limits.min = chip.freqMin - radio.freq_offset / 1e6F;
        limits.max = chip.freqMax - radio.freq_offset / 1e6F;
        break;
    case Power:
        if (sx127x)
            limits.options = radio.type <= RF_SX1273 ? all(powers1272) : all(powers1276);
        limits.min = sx126x ? -9 : -18;
        limits.max = std::min(sx126x ? 22 : 13, highestDrive());
        while (limits.options.count && limits.options.items[limits.options.count - 1].value > highestDrive())
            --limits.options.count;
        break;
    case MaxPower: limits.min = radio.pa + 1; break;
    case RxBoost: limits.active = sx126x; break;
    case Bandwidth:
        if (!lora)
            limits.options = sx127x ? all(fskWidths127x) : all(fskWidths126x);
        else if (sx128x)
            limits.options = all(loraWidths128x);
        else if (chip.family == Family::Sx1272)
            limits.options = part(all(loraWidths), 7, 3); // 125, 250 and 500
        else
            limits.options = all(loraWidths);
        break;
    case Preamble:
        // AIS is only received. For FSK the driver sends at least 32 bits, so it takes
        // every value, and always 32 with an SX128x.
        limits.active = lora || (radio.mode != RF_MODE_AIS && !sx128x);
        if (lora && sx127x)
            limits.min = 6;
        if (lora && sx128x)
            limits.min = limits.step = 2;
        break;
    case Sf:
        limits.active = lora;
        if (sx127x)
            limits.min = 6;
        if (chip.type == RF_SX1273)
            limits.max = 9;
        break;
    case Cr:
    case Sync:
    case Cad: limits.active = lora; break;
    case Bitrate:
        limits.active = !lora;
        // The driver uses a deviation of a quarter of the bit rate, and an
        // SX126x needs at least 0.6 kHz.
        limits.min = sx126x ? 2.4F : 0.5F;
        limits.max = 300;
        break;
    case Shaping:
        limits.active = !lora;
        limits.options = part(all(shapings), 0, sx126x ? 5 : 4); // BT 0.7 is last
        break;
    case Encoding:
        limits.active = !lora;
        // An SX126x takes Manchester without an error but sends whitening.
        limits.options = part(all(encodings), 0, sx126x ? 2 : 3);
        break;
    default: break;
    }
}

constexpr Field transmitFields[] = {
    {"tx_timeslot", "ms", Kind::Number, 0, 60000, Whole, Store::U16, 0, sizeof(Configuration::tx_timeslot)}};

} // namespace

extern const Group radioGroup{fields, FieldCount, sizeof(RadioConfig), narrow};
extern const Group transmitGroup{transmitFields, 1, sizeof(Configuration::tx_timeslot), nullptr};

} // namespace fw::settings
