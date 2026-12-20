#pragma once

#if defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
#include <XPowersLib.h>
extern XPowersAXP2101 PMU;
#endif

#ifdef NAWS4
#include <XPowersLib.h>
extern XPowersAXP152 PMU;
#endif
