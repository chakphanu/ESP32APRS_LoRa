#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/types.h>
#define log_d(...) ((void)0)
#define isDigit(c) isdigit(c)
#define PI 3.14159265358979323846
// The parser's coordinate formatting helpers are not called by these tests.
struct String { explicit String(const char *) {} };
