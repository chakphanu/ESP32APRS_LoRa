#include "radio_policy.h"

namespace fw::radio {

bool CadGate::deferred(uint32_t nowMs) const
{
    // Backoff is at most cadBackoffMaxMs, far below half the clock range.
    return deferUntil_ != 0 && static_cast<int32_t>(nowMs - deferUntil_) < 0;
}

CadStep CadGate::beforeScan(uint32_t nowMs)
{
    if (deferred(nowMs))
        return CadStep::Wait;
    if (waitSince_ == 0)
    {
        waitSince_ = nowMs;
    }
    else if (nowMs - waitSince_ >= cadWaitTimeoutMs)
    {
        reset();
        return CadStep::GiveUp;
    }
    return CadStep::Scan;
}

bool CadGate::afterScan(CadScan scan, uint32_t nowMs, uint32_t backoffMs)
{
    if (scan != CadScan::Busy)
    {
        reset();
        return true;
    }
    const uint32_t deadline = nowMs + backoffMs;
    deferUntil_ = deadline ? deadline : 1;
    return false;
}

void CadGate::reset()
{
    deferUntil_ = 0;
    waitSince_ = 0;
}

bool RxHold::holds(Reception seen, uint32_t nowMs, bool &forget)
{
    forget = false;
    if (seen == Reception::None)
    {
        reset();
        return false;
    }
    // Only once for each wait, so that a flickering status cannot extend it.
    if (!holding_ || (seen == Reception::Header && !header_))
    {
        holding_ = true;
        header_ = seen == Reception::Header;
        sinceMs_ = nowMs;
    }
    if (nowMs - sinceMs_ < (header_ ? frameLimitMs_ : headerLimitMs_))
        return true;
    reset();
    forget = true;
    return false;
}

} // namespace fw::radio
