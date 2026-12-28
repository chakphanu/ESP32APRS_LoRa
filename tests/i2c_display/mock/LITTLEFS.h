#pragma once
#include <Arduino.h>
struct MockFS {
    unsigned asked = 0; // Questions for the room of the files.
    unsigned usedBytes() { assert(!leased); ++asked; return 1024; }
    unsigned totalBytes() { assert(!leased); return 2048; }
};
extern MockFS LITTLEFS;
