#pragma once

#ifdef NAWS4
bool setupPower();
#elif defined(T_BEAM_S3_SUPREME) || defined(T_BEAM_S3_BPF) || defined(TTGO_T_Beam_V1_2)
void setupPower();
#endif

void PowerOn();
void PowerOff();
