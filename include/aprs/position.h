#pragma once

#include <time.h>

// Retained position state shared with the storage logger.
extern double LastLat, LastLng;
extern time_t lastTimeStamp;

void DD_DDDDDtoDDMMSS(float DD_DDDDD, int *DD, int *MM, int *SS);
