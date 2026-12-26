#pragma once

// The signal of the stations that the radios hear, for each sending station and
// radio. The caller owns the table and locks it.

#include <math.h>
#include <stdint.h>
#include <string.h>
#include "radio/rx_info.h"

namespace fw::aprs
{
struct HeardSignal
{
    int64_t rssiSum10, snrSum4;  // Of the direct frames, like the minima and maxima.
    uint32_t direct, digipeated; // Frames. Without a direct one the values are 0.
    uint32_t airtimeMs;          // Of all frames that have one.
    uint32_t used;               // Order of the last frames in the table, 0 = free.
    uint32_t snrCount; // Direct frames with an SNR measurement.
    int16_t rssiMin10, rssiMax10;
    int8_t snrMin4, snrMax4;
    uint8_t rfch; // 1 = RF1, 2 = RF2
    char call[11];
};

// The rule of the dashboard: a '*' in the path. Such a frame has the signal of a digipeater.
inline bool hasDigipeated(const char *tnc2)
{
    const char *const info = strchr(tnc2, ':');
    return memchr(tnc2, '*', info ? static_cast<size_t>(info - tnc2) : strlen(tnc2)) != nullptr;
}

namespace detail
{
// Rounded and cut to the range. A value that is no number gives 0.
inline long scaled(float value, float scale, long low, long high)
{
    const float out = value * scale;
    if (out != out)
        return 0;
    return out <= low ? low : out >= high ? high : lroundf(out);
}
}

inline const HeardSignal *findSignal(const HeardSignal *table, unsigned entries, const char *call, uint8_t rfch)
{
    if (!table || !rfch)
        return nullptr;
    for (unsigned i = 0; i < entries; ++i)
        if (table[i].rfch == rfch && !strncmp(table[i].call, call, sizeof(table[i].call) - 1))
            return &table[i];
    return nullptr;
}

// Takes a frame into the entry of its station and radio. A new one replaces the
// station that was heard longest ago. A frame without a radio is left out.
inline void noteSignal(HeardSignal *table, unsigned entries, const char *call, const rfRxInfoType &rf, bool digipeated)
{
    if (!table || !entries || !rf.rfch || !call[0])
        return;
    uint32_t last = 0;
    HeardSignal *oldest = table, *entry = nullptr;
    for (unsigned i = 0; i < entries; ++i)
    {
        HeardSignal &at = table[i];
        if (at.used > last)
            last = at.used;
        if (at.used < oldest->used)
            oldest = &at;
        if (at.rfch == rf.rfch && !strncmp(at.call, call, sizeof(at.call) - 1))
            entry = &at;
    }
    if (!entry)
    {
        entry = oldest;
        *entry = {};
        strncpy(entry->call, call, sizeof(entry->call) - 1);
        entry->rfch = rf.rfch;
    }
    entry->used = last + 1;
    entry->airtimeMs += rf.airtimeMs;

    const int16_t rssi = detail::scaled(rf.rssi, 10, INT16_MIN, INT16_MAX);
    if (digipeated)
        ++entry->digipeated;
    else
    {
        const bool first = !entry->direct++;
        if (first || rssi < entry->rssiMin10)
            entry->rssiMin10 = rssi;
        if (first || rssi > entry->rssiMax10)
            entry->rssiMax10 = rssi;
        entry->rssiSum10 += rssi;
        if (rf.lora)
        {
            const int8_t snr = detail::scaled(rf.snr, 4, INT8_MIN, INT8_MAX);
            const bool firstSnr = !entry->snrCount++;
            if (firstSnr || snr < entry->snrMin4)
                entry->snrMin4 = snr;
            if (firstSnr || snr > entry->snrMax4)
                entry->snrMax4 = snr;
            entry->snrSum4 += snr;
        }
    }
}
}
