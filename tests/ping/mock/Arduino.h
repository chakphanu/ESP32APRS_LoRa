#pragma once
#include <cstdint>
#include <cstdio>
#define log_d(...) ((void)0)
#define log_i(...) ((void)0)
class IPAddress
{
public:
    IPAddress(uint32_t address) : address_(address) {}
    operator uint32_t() const { return address_; }

private:
    uint32_t address_;
};
inline void delay(uint32_t) {}
