#pragma once
#include <Arduino.h>

namespace fs {
// The tests serve no files.
struct File
{
    operator bool() const { return false; }
    void close() {}
    size_t size() const { return 0; }
    size_t read(uint8_t *, size_t) { return 0; }
    bool isDirectory() const { return false; }
    const char *name() const { return ""; }
};
struct FS
{
    bool exists(const String &) { return false; }
    File open(const String &, const char * = "r") { return {}; }
};
} // namespace fs
using fs::File;
using fs::FS;
