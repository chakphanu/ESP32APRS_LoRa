#pragma once
#include <cstring>
constexpr size_t crashReportSize = 512;
inline const char *lastCrash = "";
inline void describeCrash(char (&text)[crashReportSize]) { std::strcpy(text, lastCrash); }
