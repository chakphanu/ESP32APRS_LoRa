#pragma once

#include <chrono>
#include <cmath>
#include <cstdint>

using byte = uint8_t;
constexpr double PI = 3.14159265358979323846;
constexpr double TWO_PI = 2 * PI;
inline double radians(double degrees) { return degrees * PI / 180.0; }
inline double degrees(double radians) { return radians * 180.0 / PI; }
inline double sq(double value) { return value * value; }
unsigned long millis();
