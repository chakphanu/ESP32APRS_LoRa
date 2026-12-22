#pragma once

#include <LibAPRSesp.h>

namespace fw::radio {

// The right to cut the supply of the radios or to stop the CPU: it holds only while the
// radios rest. The end of the claim that began the rest lets them go on, unless commit()
// has handed that over to APRS_resume(). Used by loopTask alone.
class RestClaim
{
public:
    RestClaim() = default;
    ~RestClaim()
    {
        if (ours_)
            APRS_resume();
    }
    RestClaim(const RestClaim &) = delete;
    RestClaim &operator=(const RestClaim &) = delete;

    // For a cut that leaves the supply of the radios alone, or does not look at them.
    static RestClaim unasked() { return RestClaim(RadioRest::Asleep); }

    // Never waits. False: ask again later. What was granted before stays.
    bool ask(RadioRest level)
    {
        bool began = false;
        if (APRS_rest(level, &began) != RestAnswer::Resting)
            return false;
        if (level > level_)
            level_ = level;
        ours_ = ours_ || began;
        return true;
    }
    explicit operator bool() const { return level_ != RadioRest::None; }
    // Hold is not enough: the chips go on.
    bool mayCut() const { return level_ == RadioRest::Asleep; }
    void commit() { ours_ = false; }

private:
    explicit RestClaim(RadioRest level) : level_(level) {}
    RadioRest level_ = RadioRest::None;
    bool ours_ = false;
};

} // namespace fw::radio
