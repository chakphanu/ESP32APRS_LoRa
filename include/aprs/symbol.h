#pragma once

namespace fw::aprs
{
constexpr bool isSymbolOverlay(char table) noexcept
{
    return (table >= '0' && table <= '9') || (table >= 'A' && table <= 'Z');
}
}
