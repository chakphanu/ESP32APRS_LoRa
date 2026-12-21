#pragma once

// Shared by board initialization and the factory I2C defaults.
#ifdef T_BEAM_S3_SUPREME
#define PMU_I2C_CONTROLLER (1)
#define PMU_I2C_SDA (42)
#define PMU_I2C_SCL (41)
#define PMU_IRQ (40)
#elif defined(T_BEAM_S3_BPF)
#define PMU_I2C_CONTROLLER (0)
#define PMU_I2C_SDA (8)
#define PMU_I2C_SCL (9)
#define PMU_IRQ (4)
#endif

#ifdef NAWS4
#define PMU_I2C_CONTROLLER (0)
#define PMU_I2C_SDA (13)
#define PMU_I2C_SCL (14)
#define PMU_IRQ (-1)
#endif

#ifdef TTGO_T_Beam_V1_2
#define PMU_I2C_CONTROLLER (1)
#define PMU_I2C_SDA (21)
#define PMU_I2C_SCL (22)
#define PMU_IRQ (35)
#endif

namespace fw::board::detail {

#ifdef PMU_I2C_CONTROLLER
inline constexpr int earlyPmuController = PMU_I2C_CONTROLLER;
#else
inline constexpr int earlyPmuController = -1;
#endif

#if defined(APRS_LORA_HT) && defined(IP5306)
inline constexpr int ip5306Sda = 21;
inline constexpr int ip5306Scl = 47;
#endif

} // namespace fw::board::detail
