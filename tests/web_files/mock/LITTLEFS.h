#pragma once
#include <FS.h>
struct Flash : fs::FS
{
    size_t totalBytes() { return 3538944; }
    size_t usedBytes() { return 1234567; }
};
extern Flash LITTLEFS;
