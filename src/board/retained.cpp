// Everything the firmware keeps in RTC memory, over a deep sleep or a restart.
// One file, so that the order in that memory does not follow from how the
// application is divided into files.
#include <Arduino.h>
#include "main.h"
#include "app/restart.h"
#include "aprs/position.h"
#include "aprs/telemetry.h"
#include "board/power_state.h"
#include "display/runtime.h"
#include "../aprs/history_storage.h"
#include "../aprs/telemetry_internal.h"
#include "../aprs/tx_internal.h"

RTC_DATA_ATTR bool gps_mode;
RTC_DATA_ATTR bool pwr_status = 0;

RTC_DATA_ATTR dataTLMType systemTLM;

RTC_DATA_ATTR double LastLat, LastLng;
RTC_DATA_ATTR time_t lastTimeStamp;

// setup() allocates both history tables.
RTC_DATA_ATTR pkgListType *pkgList;
RTC_DATA_ATTR TelemetryType *Telemetry;

RTC_DATA_ATTR float VBat;
RTC_DATA_ATTR bool VBat_Flag = false;
RTC_DATA_ATTR uint16_t txLostInSleep = 0; // Fills a gap: no other RTC variable moves.
RTC_DATA_ATTR float TempNTC;

RTC_NOINIT_ATTR uint16_t TLM_SEQ;
RTC_NOINIT_ATTR uint16_t IGATE_TLM_SEQ;
RTC_NOINIT_ATTR uint16_t DIGI_TLM_SEQ;
RTC_NOINIT_ATTR RestartNote restartNote;

RTC_DATA_ATTR uint8_t curTab;

RTC_DATA_ATTR RetainedCounts statOld;
