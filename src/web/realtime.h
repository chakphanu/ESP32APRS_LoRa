#pragma once

#include "radio/rx_info.h"
#include "app/task_mutex.h"
#include "aprs/packet.h"
#include "base64.hpp"
#include <cstdio>
#include <cstring>

namespace fw::web {
struct RealtimeFrame
{
    rfRxInfoType rf{};
    size_t length = 0;
    char raw[aprs::tnc2Capacity];
};

// Single pending HTTP event. A new RF packet replaces an unread one.
// The WebSocket sender never consumes this slot.
class RealtimeMailbox
{
    TaskMutex mutex;
    RealtimeFrame latest;

public:
    void publish(const char *raw, size_t length, const rfRxInfoType &rf)
    {
        std::lock_guard<TaskMutex> guard(mutex);
        latest.length = length <= sizeof(latest.raw) ? length : 0;
        if (latest.length)
        {
            std::memcpy(latest.raw, raw, length);
            latest.rf = rf;
        }
    }

    bool take(RealtimeFrame &out)
    {
        std::lock_guard<TaskMutex> guard(mutex);
        out.length = latest.length;
        if (!out.length)
            return false;
        std::memcpy(out.raw, latest.raw, out.length);
        out.rf = latest.rf;
        latest.length = 0;
        return true;
    }
};

// Room for the JSON fields, signed 32-bit measurements and a 64-bit time.
constexpr size_t realtimeCapacity(size_t length)
{
    return 160 + ((length + 2) / 3) * 4;
}

// Only LoRa measures the SNR and the frequency error, so the others send null.
inline size_t formatRealtime(char *out, size_t capacity, const char *raw, size_t length,
                             const rfRxInfoType &rf, bool lora, bool active, long long timestamp)
{
    if (length > aprs::tnc2Capacity)
        return 0;
    int prefix;
    if (active && !lora)
        prefix = std::snprintf(out, capacity,
            "{\"Active\":\"1\",\"rssi\":\"%d\",\"snr\":null,\"freqErr\":null,\"rfch\":\"%d\",\"RAW\":\"",
            (int)rf.rssi, (int)rf.rfch);
    else
        prefix = std::snprintf(out, capacity,
            "{\"Active\":\"%d\",\"rssi\":\"%d\",\"snr\":\"%d\",\"freqErr\":\"%d\",\"rfch\":\"%d\",\"RAW\":\"",
            active ? 1 : 0, active ? (int)rf.rssi : -140, active ? (int)rf.snr : 0,
            active ? (int)rf.freqErr : 0, active ? (int)rf.rfch : 0);
    if (prefix < 0 || (size_t)prefix >= capacity)
        return 0;

    size_t used = prefix;
    if (active)
    {
        if (length <= 5)
        {
            raw = "DECODE FAIL!";
            length = sizeof("DECODE FAIL!") - 1;
        }
        if (encode_base64_length(length) >= capacity - used)
            return 0;
        used += encode_base64(reinterpret_cast<const unsigned char *>(raw), length,
                              reinterpret_cast<unsigned char *>(out + used));
    }
    const int tail = std::snprintf(out + used, capacity - used, "\",\"timeStamp\":\"%lld\"}", timestamp);
    return tail > 0 && (size_t)tail < capacity - used ? used + tail : 0;
}
} // namespace fw::web
