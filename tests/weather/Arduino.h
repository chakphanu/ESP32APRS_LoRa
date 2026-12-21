#pragma once
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <sys/types.h>
#ifdef APRS_TRACE_TEST
void recordAprsLog(bool verbose, const char *format, ...);
#define log_d(...) recordAprsLog(false, __VA_ARGS__)
#define log_v(...) recordAprsLog(true, __VA_ARGS__)
#else
#define log_d(...) ((void)0)
#define log_v(...) ((void)0)
#endif
#define isDigit(c) isdigit(c)
#define PI 3.14159265358979323846
// The parser's coordinate formatting helpers are not called by these tests.
struct String { explicit String(const char *) {} };
