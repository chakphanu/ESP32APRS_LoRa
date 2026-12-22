#pragma once
#include <cstdint>

// The power to set in the radio chip of each board, and what comes out of a power
// amplifier (PA) behind it. All values are dBm. The stored power is always the one of
// the chip: nothing here changes what a chip is told, except that no board gets more
// than its highest drive. tests/radio_drive needs a row for every env.
namespace fw::board
{

enum class Pa : uint8_t
{
    None,    // None behind the chip, as far as the schematic or the maker tells.
    Fitted,  // On the board, for good.
    Own,     // The user has chosen the radio module, which may have one.
    Unknown, // Nobody has told.
};

struct DrivePoint
{
    float chip, output;
};

// More than any chip gives: only the limit of the chip counts.
inline constexpr int8_t chipLimit = 127;

struct RadioDrive
{
    Pa pa;
    int8_t factory;             // Of a new device.
    int8_t highest = chipLimit; // Only if the PA stands less than the chip gives.
    // Straight lines between the points, nothing outside. None: not known.
    const DrivePoint *curve = nullptr;
    uint8_t points = 0;
};

#if defined(BUOY) // Together with one of the boards below.
inline constexpr RadioDrive radioDrives[] = {{Pa::Unknown, 22}};
#elif defined(T_BEAM_S3_BPF)
// The maker: a drive of 10 dBm, 12 at most. No output is published.
inline constexpr RadioDrive radioDrives[] = {{Pa::Fitted, 10, 12}};
#elif defined(T_BEAM_S3_1W)
// The maker's table up to 5, then the end of the graph for 433 MHz, whose drive of 22 is
// inferred. From 5 to 22 the line is a guess without data.
inline constexpr DrivePoint oneWattCurve[] = {{-9, 3}, {-6, 8.6F}, {-5, 10}, {0, 14}, {5, 18}, {22, 33}};
inline constexpr RadioDrive radioDrives[] = {
    {Pa::Fitted, 10, chipLimit, oneWattCurve, sizeof(oneWattCurve) / sizeof(oneWattCurve[0])}};
#elif defined(APRS_LORA_HT)
// Nobody has told of a PA: only the gain that this firmware has always set for it.
inline constexpr RadioDrive radioDrives[] = {{Pa::Unknown, 10}};
#elif defined(NAWS4)
inline constexpr RadioDrive radioDrives[] = {{Pa::Unknown, 20}, {Pa::Unknown, 20}};
#elif defined(APRS_LORA_DONGLE) && defined(VHF)
inline constexpr RadioDrive radioDrives[] = {{Pa::Unknown, 20}};
#elif defined(APRS_LORA_DONGLE) || defined(LORA_TRACKER) || defined(BV5DJ_BOARD)
inline constexpr RadioDrive radioDrives[] = {{Pa::Unknown, 10}};
#elif defined(TTGO_T1) || defined(ESP32C3_MINI) || defined(ESP32_DIY_LoRa_GPS) || defined(ESP32_C6_DEVKIT) || \
    defined(CONFIG_IDF_TARGET_ESP32C6) // The env of the C6 has the name of the HT-CT62.
inline constexpr RadioDrive radioDrives[] = {{Pa::Own, 10}};
#elif defined(TTGO_LORA32_V1) || defined(TTGO_LORA32_V1_6) || defined(TTGO_LORA32_V21) || defined(TTGO_T_Beam_V1_2) || \
    defined(T_BEAM_S3_SUPREME) || defined(HELTEC_V3_GPS) || defined(HELTEC_HTIT_TRACKER) || defined(HT_CT62)
inline constexpr RadioDrive radioDrives[] = {{Pa::None, 10}};
#else // A board without a row.
#define FW_BOARD_WITHOUT_RADIO_DRIVE
inline constexpr RadioDrive radioDrives[] = {{Pa::Unknown, 10}, {Pa::Unknown, 10}};
#endif

// radio is 1 or 2.
constexpr const RadioDrive &radioDrive(unsigned radio) { return radioDrives[radio - 1]; }
constexpr int8_t safeDrive(unsigned radio, int8_t power)
{
    return power > radioDrive(radio).highest ? radioDrive(radio).highest : power;
}

struct RadioOutput
{
    bool known;
    float dBm; // Never more than an estimate.
};

// After the PA, for a drive in dBm. Only for display. gain and maxPower are the settings of
// the user, for a module or an amplifier that no row knows; a gain of 0 says nothing.
constexpr RadioOutput radioOutput(unsigned radio, float drive, int gain, int maxPower)
{
    const RadioDrive &row = radioDrive(radio);
    for (unsigned i = 1; i < row.points; ++i)
    {
        const DrivePoint &low = row.curve[i - 1], &high = row.curve[i];
        if (drive >= low.chip && drive <= high.chip)
            return {true, low.output + (drive - low.chip) * (high.output - low.output) / (high.chip - low.chip)};
    }
    if (row.points || gain <= 0)
        return {false, 0};
    return {true, drive + gain > maxPower ? maxPower : drive + gain};
}

} // namespace fw::board
