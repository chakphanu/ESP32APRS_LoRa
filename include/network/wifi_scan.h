#pragma once

#include <stdint.h>

namespace fw::network {

// The WiFi library has one scan result. WiFiMulti reads it by pointer and scanDelete()
// frees it, so whoever scans, reads or deletes it holds this meanwhile. Not recursive.
class ScanLease
{
public:
    // Waits at most this long for who holds it now. Zero does not wait.
    explicit ScanLease(uint32_t waitMs = 0);
    ~ScanLease();
    ScanLease(const ScanLease &) = delete;
    ScanLease &operator=(const ScanLease &) = delete;
    explicit operator bool() const { return held_; }

private:
    const bool held_;
};

} // namespace fw::network
