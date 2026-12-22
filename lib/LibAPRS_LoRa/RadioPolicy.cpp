#include "RadioPolicy.hpp"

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

} // namespace fw::radio
