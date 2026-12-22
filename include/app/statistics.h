#pragma once

#include <stdint.h>
#include <time.h>

typedef struct statisticStruct
{
	uint32_t allCount;
	uint32_t tncCount;
	uint32_t isCount;
	uint32_t locationCount;
	uint32_t wxCount;
	uint32_t digiCount;
	uint32_t errorCount;
	uint32_t dropCount;
	uint32_t rf2inet;
	uint32_t inet2rf;
	uint32_t inet2rfOwn;      // Messages from APRS-IS for this device.
	uint32_t inet2rfNotHeard; // Messages from APRS-IS whose addressee was not heard on RF.
	uint32_t inet2rfRepeated; // Lines from APRS-IS that went out on RF a moment ago.
	uint32_t txCount;
	uint32_t rxCount;
} statusType;

extern statusType status;
// Whole frames from a radio since the start, also those that found no place in the queue. Any task.
// Not in statusType, whose copy lies before other data in the RTC memory.
uint32_t radioFrames();
extern time_t systemUptime;
extern unsigned long upTimeStamp;
