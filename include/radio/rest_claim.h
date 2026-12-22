#pragma once

#include <LibAPRSesp.h>

namespace fw::radio {

// The right to cut the supply of the radios or to stop the CPU: it holds only while the
// radios rest. Its end lets them go on, unless commit() has handed that over to
// APRS_resume(). Used by loopTask alone.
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

    // For a cut that does not look at the radios.
    static RestClaim unasked() { return RestClaim(true); }

    // Never waits. False: ask again later.
    bool ask(RadioRest level)
    {
        granted_ = ours_ = APRS_rest(level) == RestAnswer::Resting;
        return granted_;
    }
    explicit operator bool() const { return granted_; }
    void commit() { ours_ = false; }

private:
    explicit RestClaim(bool granted) : granted_(granted) {}
    bool granted_ = false, ours_ = false;
};

} // namespace fw::radio
