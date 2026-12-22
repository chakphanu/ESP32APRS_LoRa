#pragma once
#include <Arduino.h>
struct File {
    bool valid=true;
    explicit operator bool() const { return valid; }
    size_t write(const uint8_t *data, size_t size);
    void close();
};
struct MockFS {
    bool exists(const char *path);
    File open(const char *path,const char *mode);
};
extern MockFS LITTLEFS;
