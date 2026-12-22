#pragma once

#include <cstdint>

namespace fw::power {

// Whether the radio may wake the next sleep. A pin that stays high, or noise, would else keep
// the device awake. After two wakes in a row without a packet one sleep takes its full time,
// and from then on every other one until a packet comes or a sleep passes quietly.
class FalseWakes
{
public:
    // Before a sleep. packets: received by radio since the start.
    bool mayArm(uint32_t packets)
    {
        if (woken_)
            count_ = packets == packets_ ? count_ + 1 : 0;
        else if (armed_)
            count_ = 0;
        woken_ = false;
        packets_ = packets;
        armed_ = count_ < limit;
        if (!armed_)
            count_ = limit - 1;
        return armed_;
    }
    void wokenByRadio() { woken_ = true; }

private:
    static constexpr uint8_t limit = 2;
    uint32_t packets_ = 0;
    uint8_t count_ = 0;
    bool armed_ = false, woken_ = false;
};

} // namespace fw::power
