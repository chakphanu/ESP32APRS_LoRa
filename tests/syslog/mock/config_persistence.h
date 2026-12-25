#pragma once
#include <cstdint>
namespace fw::settings {
uint32_t generation();
struct Read
{
    explicit operator bool() const;
};
} // namespace fw::settings
