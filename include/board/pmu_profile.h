#pragma once

// Board PMU model, independent of vendor headers and runtime readiness.
#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
#define FW_BOARD_HAS_AXP2101 1
#else
#define FW_BOARD_HAS_AXP2101 0
#endif
