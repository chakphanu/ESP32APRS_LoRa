#pragma once
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

using String = std::string;
#define log_d(...) (void)snprintf(nullptr, 0, __VA_ARGS__)
#define log_e(...) (void)snprintf(nullptr, 0, __VA_ARGS__)
struct Chip { unsigned getFreeSketchSpace() { return 0x1e0000; } };
inline Chip ESP;
inline unsigned waited;
inline void delay(unsigned ms) { waited += ms; }
