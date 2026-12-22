#pragma once

struct Console
{
    template <typename T>
    void println(const T &) {}
};
namespace fw::bus {
inline Console *consoleStream() { return nullptr; }
} // namespace fw::bus
