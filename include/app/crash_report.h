#pragma once

#include <cstddef>

constexpr size_t crashReportSize = 512;

// What the chip kept in flash of the last crash, in one line: the task, the build, the cause and the
// addresses for addr2line with the .elf file of that build. Empty without one. It stays over a restart
// and a firmware update, until the next crash. Reads up to 64 KB of flash.
void describeCrash(char (&text)[crashReportSize]);
