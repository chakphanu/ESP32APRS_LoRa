#pragma once

namespace fw::aprs {

constexpr bool isCompressedSymbolTable(char c) noexcept
{
    return c == '/' || c == '\\' || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'j');
}

} // namespace fw::aprs
