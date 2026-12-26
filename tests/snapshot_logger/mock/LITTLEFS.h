#pragma once
#include <Arduino.h>
struct File {
    bool valid=true;
    size_t at=0;
    explicit operator bool() const { return valid; }
    size_t size() const;
    bool seek(size_t offset);
    size_t read(uint8_t *data, size_t size);
    size_t write(const uint8_t *data, size_t size);
    void close();
};
struct MockFS {
    const char *mountpoint() const { return "/littlefs"; }
    bool exists(const char *path);
    File open(const char *path,const char *mode);
};
extern MockFS LITTLEFS;
