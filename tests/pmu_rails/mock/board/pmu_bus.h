#pragma once
extern bool busFree;
namespace fw::bus {
struct I2cVendorLease
{
    I2cVendorLease(int, int) {}
    explicit operator bool() const { return busFree; }
};
}
namespace fw::board { inline int pmuDevice() { return 0; } }
