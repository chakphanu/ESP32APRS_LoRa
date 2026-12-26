#pragma once

#include <stdint.h>
#include <time.h>
#include <atomic>

template <typename Counter>
struct PacketCounts
{
    Counter allCount;
    Counter tncCount;
    Counter isCount;
    Counter locationCount;
    Counter wxCount;
    Counter digiCount;
    Counter errorCount;
    Counter dropCount;
    Counter rf2inet;
    Counter inet2rf;
    Counter inet2rfOwn;      // Messages from APRS-IS for this device.
    Counter inet2rfNotHeard; // Messages from APRS-IS whose addressee was not heard on RF.
    Counter inet2rfRepeated; // Lines from APRS-IS that went out on RF a moment ago.
    Counter txCount;
    Counter rxCount;
};

// Keep the retained layout plain. Only the live counters have concurrent writers.
using RetainedCounts = PacketCounts<uint32_t>;
using statusType = PacketCounts<std::atomic<uint32_t>>;
static_assert(sizeof(RetainedCounts) == 15 * sizeof(uint32_t));

extern statusType status;
// Whole frames from a radio since the start, also those that found no place in the queue. Any task.
// Not in RetainedCounts, which lies before other data in the RTC memory.
uint32_t radioFrames();
