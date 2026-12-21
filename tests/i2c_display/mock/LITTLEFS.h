#pragma once
#include <Arduino.h>
struct MockFS {
    unsigned usedBytes() { assert(!leased); return 1024; }
    unsigned totalBytes() { assert(!leased); return 2048; }
};
extern MockFS LITTLEFS;
