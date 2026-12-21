#pragma once

#ifndef BOOT_PIN
#ifdef __XTENSA__
#define BOOT_PIN 0
#else
#define BOOT_PIN 9
#endif
#endif

#ifdef APRS_LORA_HT
#define ROTARY_ENCODER_A_PIN 1
#define ROTARY_ENCODER_B_PIN 2
#define ROTARY_ENCODER_BUTTON_PIN 0
#endif

#ifdef BV5DJ_BOARD
#define BUTTON_LEFT 27
#define BUTTON_RIGHT 32
#define BUTTON_UP 34
#define BUTTON_DOWN 35
#define KEEP_ALIVE 25 // Trigger pad in PCB
#define GPS_PPS 26    // GPS PPS pin
#endif

namespace fw::board {

#ifdef T_BEAM_S3_BPF
inline constexpr int bpfTaskOutputPin = 16;
#endif
#ifdef NAWS4
inline constexpr int naws4PmuRecoveryPin = 3;
#endif

} // namespace fw::board
