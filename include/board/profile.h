#pragma once

// The board of this build: fw::board::profile, and FW_HAS_... as 0 or 1 for the parts that
// need code of their own. Only this header selects by the name of a board. README.md tells
// how to add one. The library of the radio includes this without the path of include/, so the
// headers of the profiles name each other from where they are.
#include "profile_types.h"

#if defined(ESP32_C6_DEVKIT) // Before HT_CT62, which its env also defines.
#include "profiles/esp32_c6_devkit.h"
#elif defined(HT_CT62)
#include "profiles/ht_ct62.h"
#elif defined(LORA_TRACKER)
#include "profiles/lora_tracker.h"
#elif defined(ESP32C3_MINI)
#include "profiles/esp32c3_mini.h"
#elif defined(TTGO_T1)
#include "profiles/ttgo_t1.h"
#elif defined(ESP32_SH1106) // Before TTGO_LORA32_V1, which its env also defines.
#include "profiles/esp32_sh1106.h"
#elif defined(TTGO_LORA32_V1)
#include "profiles/ttgo_lora32_v1.h"
#elif defined(TTGO_LORA32_V1_6)
#include "profiles/ttgo_lora32_v1_6.h"
#elif defined(TTGO_LORA32_V21)
#include "profiles/ttgo_lora32_v21.h"
#elif defined(TTGO_T_Beam_V1_2)
#include "profiles/ttgo_t_beam_v1_2.h"
#elif defined(ESP32_DIY_LoRa_GPS)
#include "profiles/esp32_diy_lora_gps.h"
#elif defined(T_BEAM_S3_SUPREME)
#include "profiles/t_beam_s3_supreme.h"
#elif defined(T_BEAM_S3_BPF)
#include "profiles/t_beam_s3_bpf.h"
#elif defined(T_BEAM_S3_1W)
#include "profiles/t_beam_s3_1w.h"
#elif defined(HELTEC_V3_GPS)
#include "profiles/heltec_v3.h"
#elif defined(HELTEC_HTIT_TRACKER)
#include "profiles/heltec_tracker.h"
#elif defined(APRS_LORA_HT)
#include "profiles/aprs_lora_ht.h"
#elif defined(APRS_LORA_DONGLE)
#include "profiles/aprs_lora_dongle.h"
#elif defined(NAWS4)
#include "profiles/naws4.h"
#elif defined(BV5DJ_BOARD)
#include "profiles/bv5dj.h"
#elif defined(OWN_BOARD)
#include "profiles/own_board.h"
#else
#error "No profile for this board: add one in include/board/profiles and a line in include/board/profile.h, or build with -DOWN_BOARD."
#endif

#ifdef BUOY // Together with one of the boards above.
#include "profiles/buoy.h"
#endif

namespace fw::board {

#ifdef BUOY
inline constexpr Profile profile = asBuoy(ownProfile);
#else
inline constexpr const Profile &profile = ownProfile;
#endif

// The bus of the PMU, without pins on a board that has none.
inline constexpr I2c pmuI2c = profile.pmu.bus < 0 ? I2c{} : profile.pmu.bus == 0 ? profile.i2c : profile.i2c1;

} // namespace fw::board

#ifndef FW_HAS_AXP2101
#define FW_HAS_AXP2101 0
#endif
#ifndef FW_HAS_AXP152
#define FW_HAS_AXP152 0
#endif
#ifndef FW_HAS_IP5306
#define FW_HAS_IP5306 0
#endif
#ifndef FW_HAS_BATTERY_ADC
#define FW_HAS_BATTERY_ADC 0
#endif
#ifndef FW_HAS_FAN
#define FW_HAS_FAN 0
#endif
#ifndef FW_HAS_ENCODER
#define FW_HAS_ENCODER 0
#endif
#ifndef FW_HAS_PIXELS
#define FW_HAS_PIXELS 0
#endif
#ifndef FW_IS_BUOY
#define FW_IS_BUOY 0
#endif
