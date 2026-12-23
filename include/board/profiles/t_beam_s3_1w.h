#pragma once

// LilyGO T-Beam 1W. DIO2 of the SX1262 switches between RX and TX in the module; its Ctrl
// pin only powers the LNA, high in RX.
#define FW_HAS_FAN 1
#define FW_HAS_BATTERY_ADC 1

// T-Beam 1W V1.0, sheets 3 and 4. These are physical connections.
// User settings may select different pins and must be checked separately.
namespace fw::board::tbeam1w {

inline constexpr int8_t radioPower = 40;
inline constexpr int8_t radioLna = 21;
inline constexpr int8_t radioDio1 = 1;
inline constexpr int8_t radioBusy = 38;
inline constexpr int8_t radioReset = 3;
inline constexpr int8_t radioCs = 15;
inline constexpr int8_t radioSck = 13;
inline constexpr int8_t radioMiso = 12;
inline constexpr int8_t radioMosi = 11;
inline constexpr int8_t fanPwm = 41;

} // namespace fw::board::tbeam1w

namespace fw::board {

// The maker's table up to 5, then the end of the graph for 433 MHz, whose drive of 22 is
// inferred. From 5 to 22 the line is a guess without data.
inline constexpr DrivePoint oneWattCurve[] = {{-9, 3}, {-6, 8.6F}, {-5, 10}, {0, 14}, {5, 18}, {22, 33}};

inline constexpr Profile ownProfile = {
    .name = "LilyGo T-Beam-1W",
    .file = "TBEAM_S3_1W",
    .radio = {{.chip = RF_SX1262,
               .pins = {tbeam1w::radioCs, tbeam1w::radioSck, tbeam1w::radioMiso, tbeam1w::radioMosi,
                        tbeam1w::radioReset, tbeam1w::radioBusy, tbeam1w::radioDio1, -1, tbeam1w::radioLna, false},
               .drive = {Pa::Fitted, 10, chipLimit, oneWattCurve, sizeof(oneWattCurve) / sizeof(oneWattCurve[0])},
               .gain = 19, .maxOutput = 36, .rxGain = 15, .lnaWasTx = true,
               // The TCXO takes 2.85 to 3.15 V, and the PA more than 800 us to get ready. The
               // current is the most that the chip gives, as in the example of the maker.
               .tcxo = 3.0F, .currentLimit = 140, .slowRamp = true}},
    .uart0 = {44, 43},
    .uart1 = {5, 6, true},
    .gnss = true,
    .gnssSoldered = true, // L76K
    .i2c = {8, 9},
    .power = {tbeam1w::radioPower, true},
    .wired = Wired::Radio | Wired::Uart1 | Wired::I2c | Wired::Power,
    .atPort = 4,
    .battery = {4, -1, 333.289F},
    .fan = {tbeam1w::fanPwm, 14},
    .radioSupply = tbeam1w::radioPower,
    // The module and its supply. The board can power it also with the radio off in the settings.
    .taken = pinMask(tbeam1w::radioCs, tbeam1w::radioSck, tbeam1w::radioMiso, tbeam1w::radioMosi, tbeam1w::radioReset,
                     tbeam1w::radioBusy, tbeam1w::radioDio1, tbeam1w::radioLna, tbeam1w::radioPower, tbeam1w::fanPwm),
    // BOOT 0, PPS 7, panel and QWIIC 8 and 9, CS of the SD card 10, GNSS wake 16, button 2 17, LED 18.
    .notSerial = pinMask(0, 7, 8, 9, 10, 16, 17, 18),
    .notAnalog = pinMask(5, 6), // GNSS
    .header = pinMask(2, 39, 42, 43, 44, 45, 46, 47, 48),
};

} // namespace fw::board
