#pragma once
#include <FS.h>
struct Flash : fs::FS
{
    size_t totalBytes() { return 3538944; }
    size_t usedBytes() { return 1234567; }
    bool formats = true;
    bool format()
    {
        if (formats)
            files.clear();
        return formats;
    }
};
extern Flash LITTLEFS;
