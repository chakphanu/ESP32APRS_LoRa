#pragma once

namespace fw::board {

#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
inline constexpr int batteryAdcPin = -1;
inline constexpr int batteryGatePin = -1;
#elif defined(HELTEC_HTIT_TRACKER)
inline constexpr int batteryAdcPin = 1;
inline constexpr int batteryGatePin = 2;
#elif defined(HELTEC_V3_GPS)
inline constexpr int batteryAdcPin = 1;
inline constexpr int batteryGatePin = 37;
#elif defined(APRS_LORA_HT)
inline constexpr int batteryAdcPin = 3;
inline constexpr int batteryGatePin = -1;
#elif defined(T_BEAM_S3_1W)
inline constexpr int batteryAdcPin = 4;
inline constexpr int batteryGatePin = -1;
#elif defined(BUOY)
inline constexpr int batteryAdcPin = 0;
inline constexpr int batteryGatePin = -1;
#else
inline constexpr int batteryAdcPin = -1;
inline constexpr int batteryGatePin = -1;
#endif

#ifdef T_BEAM_S3_1W
inline constexpr int fanAdcPin = 14;
#else
inline constexpr int fanAdcPin = -1;
#endif

} // namespace fw::board
