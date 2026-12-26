#pragma once

// How busy the channel of a radio is: the airtime of the frames of the last hour
// and the CRC errors since the start.

#include <stdint.h>

namespace fw::radio
{
struct RxLoadReading
{
    uint32_t airtimeMs; // Of the last 55 to 60 minutes. A lower bound if only some frames tell it.
    bool airtimeKnown;  // False: frames came, and none of them tells its airtime.
    uint32_t crcErrors; // Since the start.
};

// Counters of one radio, in 12 buckets of 5 minutes. The caller gives the time
// in ms, which may wrap, and locks the object.
class RxLoad
{
public:
    static constexpr uint32_t bucketMs = 5 * 60 * 1000;
    static constexpr unsigned buckets = 12;

    // A frame that was received, also one with a CRC error. airtimeMs 0 = unknown.
    void add(uint32_t nowMs, uint32_t airtimeMs, bool crcError)
    {
        advance(nowMs);
        airtime_[head_] += airtimeMs;
        if (!airtimeMs)
            unknown_ |= 1u << head_;
        if (crcError)
            ++crcErrors_;
    }

    RxLoadReading read(uint32_t nowMs)
    {
        advance(nowMs);
        uint32_t sum = 0;
        for (const uint32_t bucket : airtime_)
            sum += bucket;
        return {sum, sum || !unknown_, crcErrors_};
    }

private:
    // Empties the buckets whose time has come again.
    void advance(uint32_t nowMs)
    {
        const uint32_t passed = (nowMs - startMs_) / bucketMs;
        startMs_ += passed * bucketMs;
        for (uint32_t i = 0; i < passed && i < buckets; ++i)
        {
            head_ = (head_ + 1) % buckets;
            airtime_[head_] = 0;
            unknown_ &= ~(1u << head_);
        }
    }

    uint32_t airtime_[buckets]{};
    uint32_t startMs_ = 0; // Of the newest bucket.
    uint32_t crcErrors_ = 0;
    uint16_t unknown_ = 0; // A bit for each bucket with a frame of unknown airtime.
    uint8_t head_ = 0;
};
} // namespace fw::radio

// Of radio 1 or 2, any task. Zero for a radio that the build does not have.
fw::radio::RxLoadReading APRS_rxLoad(uint8_t channel);
