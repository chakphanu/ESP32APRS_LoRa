#include "radio_policy.h"

namespace fw::radio {

bool CadGate::deferred(uint32_t nowMs) const
{
    return nowMs - waitSince_ < nextScanMs_;
}

CadStep CadGate::beforeScan(uint32_t nowMs)
{
    if (deferred(nowMs))
        return CadStep::Wait;
    if (!nextScanMs_) // No busy scan yet for this frame.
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
    const uint32_t elapsed = nowMs - waitSince_;
    if (scan != CadScan::Busy || elapsed >= cadWaitTimeoutMs)
    {
        reset();
        return true;
    }
    // RadioMachine also asks deferred() before calling beforeScan().
    const uint32_t remaining = cadWaitTimeoutMs - elapsed;
    nextScanMs_ = backoffMs < remaining ? elapsed + backoffMs : cadWaitTimeoutMs;
    return false;
}

void CadGate::reset()
{
    nextScanMs_ = 0;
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
