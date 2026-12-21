#pragma once
#include <Arduino.h>
struct File {
    bool valid=true;
    explicit operator bool() const { return valid; }
    void println(const char *text);
    void println(const String &text) { println(text.c_str()); }
    void close();
};
struct MockFS {
    bool exists(const char *path);
    File open(const char *path,const char *mode);
};
extern MockFS LITTLEFS;
